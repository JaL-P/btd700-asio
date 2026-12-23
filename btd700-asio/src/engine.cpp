// BTD 700 ASIO driver
// Copyright (C) 2026 JaLP
//
// This file is part of BTD 700 ASIO.
//
// BTD 700 ASIO is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// BTD 700 ASIO is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with BTD 700 ASIO. If not, see <https://www.gnu.org/licenses/>.

#include "engine.h"
#include <avrt.h>
#include <process.h>
#include <realtimeapiset.h>
#include <timeapi.h>
#include <cmath>
#include "log.h"

static constexpr uint32_t kMaxPreroll = 16;     // render events before the host is started regardless
static constexpr double kMicWaitMs = 500;       // longest wait for the mic at start-up
static constexpr double kStartLossMs = 1000;    // no event at all after Start
static constexpr uint32_t kMissesToFallBack = 8;
static constexpr uint32_t kReadyToRecover = 64;
static constexpr uint32_t kOwedCycles = 3;      // see settleReady; must be well below kMissesToFallBack
static constexpr double kMicLossMs = 1000;      // no microphone data for this long
static constexpr uint32_t kMaxWriteFails = 10;

Engine::Engine(std::shared_ptr<EngineShared> sh, std::unique_ptr<IBackend> be, const EngineParams& p)
    : sh_(std::move(sh)), be_(std::move(be)), p_(p) {
  cmdEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  ackEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
  const size_t n = (p.frames + 15) & ~size_t(15);  // keeps each half 64-byte aligned
  mem_.assign(n * 6 + 16, 0);
  int32_t* b = (int32_t*)(((uintptr_t)mem_.data() + 63) & ~uintptr_t(63));
  for (int h = 0; h < 2; h++) {
    out_[0][h] = b + n * h;
    out_[1][h] = b + n * (2 + h);
    in_[h] = b + n * (4 + h);
  }
  hist_.assign(5000, 0);
}

Engine::~Engine() {
  if (thread_) CloseHandle(thread_);
  CloseHandle(cmdEvent_);
  CloseHandle(ackEvent_);
  if (timer_) CloseHandle(timer_);
}

// ---- host side ----

unsigned __stdcall Engine::thunk(void* p) {
  std::unique_ptr<std::shared_ptr<Engine>> self((std::shared_ptr<Engine>*)p);
  (*self)->threadMain();
  return 0;  // the CRT holds a reference on this module until the thread has ended
}

void Engine::send(Cmd c) {
  cmd_ = c;
  SetEvent(cmdEvent_);
  HANDLE h[2] = {ackEvent_, thread_};
  if (WaitForMultipleObjects(2, h, FALSE, 2000) == WAIT_TIMEOUT) {
    logf(LogLevel::Error, "audio thread is slow to answer command %d (is the host blocking in bufferSwitch?)", (int)c);
    WaitForMultipleObjects(2, h, FALSE, INFINITE);
  }
}

HRESULT Engine::open(OpenError& err, bool& failedCapture) {
  auto* self = new std::shared_ptr<Engine>(shared_from_this());
  thread_ = (HANDLE)_beginthreadex(nullptr, 0, thunk, self, 0, nullptr);
  if (!thread_) { delete self; err.hr = E_OUTOFMEMORY; return err.hr; }
  send(Open);
  err = err_; failedCapture = errCapture_;
  return result_;
}

HRESULT Engine::start(OpenError& err, bool& failedCapture) {
  send(Start);
  err = err_; failedCapture = errCapture_;
  return result_;
}

void Engine::stop() { send(Stop); }
void Engine::setRate(uint32_t r) { p_.rate = r; send(Rate); }

void Engine::close() {
  if (!thread_) return;
  cmd_ = Exit;
  SetEvent(cmdEvent_);
  WaitForSingleObject(thread_, INFINITE);
  CloseHandle(thread_);
  thread_ = nullptr;
}

void Engine::detach() {
  p_.cb = {};
  selfStop_ = true;
  cmd_ = Exit;
  SetEvent(cmdEvent_);
}

// ---- audio thread ----

void Engine::threadMain() {
  sh_->audioTid = GetCurrentThreadId();
  const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  DWORD task = 0;
  HANDLE mm = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
  if (mm) AvSetMmThreadPriority(mm, AVRT_PRIORITY_CRITICAL);
  else {
    logf(LogLevel::Error, "the Pro Audio thread priority is not available (error %lu)", GetLastError());
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
  }

  for (bool quit = false; !quit;) {
    Cmd c = cmd_.exchange(None);
    if (c == None) { WaitForSingleObject(cmdEvent_, INFINITE); continue; }
    switch (c) {
      case Open:
        result_ = openStreams();
        SetEvent(ackEvent_);
        break;
      case Start: {
        selfStop_ = false;
        result_ = doStart();
        const bool ok = SUCCEEDED(result_);
        running_ = ok;
        SetEvent(ackEvent_);
        if (!ok) break;
        const End e = run();
        stopStreams();
        if (e == End::Lost) closeStreams();  // frees the device so it can be opened again
        sh_->posValid = false;
        // Record the loss before start() can be accepted again, so that a new start settles exactly this one.
        if (e == End::Lost) { sh_->lossActive = true; sh_->flags |= kLost; }
        running_ = false;
        if (e == End::Lost) SetEvent(sh_->workerEvent);
        break;
      }
      case Stop:
        SetEvent(ackEvent_);
        break;
      case Rate:
        closeStreams();  // the next start reopens them
        SetEvent(ackEvent_);
        break;
      case Exit: quit = true; break;
      default: break;
    }
  }
  closeStreams();
  be_.reset();
  if (mm) AvRevertMmThreadCharacteristics(mm);
  if (SUCCEEDED(co)) CoUninitialize();
  DWORD me = GetCurrentThreadId();
  sh_->audioTid.compare_exchange_strong(me, 0);  // the id may be reused by another thread
}

HRESULT Engine::openStreams() {
  err_ = {}; errCapture_ = false;
  HRESULT hr = S_OK;
  if (p_.out[0] || p_.out[1]) {
    hr = be_->open(false, p_.rate, p_.frames, r_, err_);
    if (FAILED(hr)) { err_.hr = hr; return hr; }
    rInfo_ = r_->info();
  }
  if (p_.in) {
    hr = be_->open(true, p_.rate, p_.frames, c_, err_);
    if (FAILED(hr)) { err_.hr = hr; errCapture_ = true; closeStreams(); return hr; }
    cInfo_ = c_->info();
    fifo_.init(std::max({8 * p_.frames, p_.rate / 5, 8 * cInfo_.period, 8 * rInfo_.period}));
  }
  fresh_ = true;
  return S_OK;
}

void Engine::closeStreams() { r_.reset(); c_.reset(); }
void Engine::stopStreams() { if (r_) r_->stop(); if (c_) c_->stop(); }

HRESULT Engine::prime() {
  if (!r_) return S_OK;
  const uint32_t n = rInfo_.shared ? std::min(rInfo_.period + p_.frames, rInfo_.bufferFrames) : p_.frames;
  uint8_t* b;
  HRESULT hr = r_->getBuffer(n, &b);
  if (SUCCEEDED(hr)) hr = r_->releaseBuffer(n, true);
  written_ = n;
  return hr;
}

HRESULT Engine::doStart() {
  HRESULT hr = S_OK;
  for (int attempt = 0; attempt < 2; attempt++) {
    const bool open = (r_ || !(p_.out[0] || p_.out[1])) && (c_ || !p_.in);
    if (!open) {
      closeStreams();
      hr = openStreams();
      if (FAILED(hr)) return hr;
    } else if (!fresh_) {
      if (r_) hr = r_->reset();
      if (c_ && SUCCEEDED(hr)) hr = c_->reset();
      if (FAILED(hr)) { closeStreams(); continue; }
    }
    fresh_ = false;
    st_.clear();
    std::fill(hist_.begin(), hist_.end(), 0u);
    histCount_ = 0;
    half_ = 0; pos_ = 0; preroll_ = true; pendingHalf1_ = false;
    events_ = steady_ = 0;
    readyMisses_ = readyStreak_ = writeFails_ = 0;
    owed_ = false; owedCycles_ = 0;
    fifo_.clear();
    reserve_ = {0, 0};
    micSync_ = true; micReprime_ = micLostSent_ = false;
    micPackets_ = ageCount_ = micWindow_ = 0;
    micMinLevel_ = UINT32_MAX;
    pipeCount_ = pipeSkip_ = 0;
    blockMs_ = 1000.0 * p_.frames / p_.rate;
    periodMs_ = r_ ? 1000.0 * rInfo_.period / p_.rate : 1000.0 * cInfo_.period / p_.rate;
    // Block timestamps come from the precise interrupt time, shifted once onto the timeGetTime() base.
    ULONGLONG it;
    QueryInterruptTimePrecise(&it);
    clockOffsetNs_ = (int64_t)timeGetTime() * 1000000 - (int64_t)it * 100;

    hr = prime();
    if (r_) ResetEvent(r_->event());
    if (c_) ResetEvent(c_->event());
    if (SUCCEEDED(hr) && c_) { hr = c_->start(); errCapture_ = FAILED(hr); }
    if (SUCCEEDED(hr) && r_) hr = r_->start();
    if (SUCCEEDED(hr)) {
      tStart_ = tLastRender_ = tLastCapture_ = tFirstPacket_ = tLastPacket_ = qpcNow();
      return S_OK;
    }
    err_ = {hr, false};
    stopStreams();
    closeStreams();
  }
  return hr;
}

Engine::End Engine::lost(HRESULT hr) {
  sh_->log(Ev::Lost, (int64_t)st_.switches.load(), (double)(uint32_t)hr, qpcMs(qpcNow() - (r_ ? tLastRender_ : tLastCapture_)));
  return End::Lost;
}

Engine::End Engine::run() {
  HANDLE h[3];
  DWORD n = 0, iR = 99, iC = 99;
  h[n++] = cmdEvent_;
  if (r_) { iR = WAIT_OBJECT_0 + n; h[n++] = r_->event(); }
  if (c_) { iC = WAIT_OBJECT_0 + n; h[n++] = c_->event(); }
  const double lossMs = std::max(100.0, 4 * std::max(periodMs_, blockMs_));

  for (;;) {
    DWORD w = WaitForMultipleObjects(n, h, FALSE, 50);
    const int64_t t = qpcNow();
    if (stopRequested()) return End::Ok;
    if (w == WAIT_FAILED) return lost(HRESULT_FROM_WIN32(GetLastError()));
    ULONGLONG it;
    QueryInterruptTimePrecise(&it);
    tNs_ = (int64_t)it * 100 + clockOffsetNs_;

    if (w == iC) {
      const int64_t prev = tLastCapture_;
      tLastCapture_ = t;
      if (!drainMic(t)) return lost(AUDCLNT_E_DEVICE_INVALIDATED);
      if (!r_) {
        if (!preroll_) addInterval(qpcMs(t - prev));
        const End e = captureEvent(t);
        if (e == End::Lost || stopRequested()) return e;
      }
    }
    // The main stream decides whether the device is alive.
    const HANDLE main = r_ ? r_->event() : c_->event();
    const int64_t last = r_ ? tLastRender_ : tLastCapture_;
    const double limit = last == tStart_ ? kStartLossMs : lossMs;
    if (r_ && w != iR && qpcMs(t - last) > limit && WaitForSingleObject(main, 0) == WAIT_OBJECT_0) w = iR;
    if (r_ && w == iR) {
      if (c_ && !drainMic(t)) return lost(AUDCLNT_E_DEVICE_INVALIDATED);
      const End e = renderEvent(t);
      if (e == End::Lost || stopRequested()) return e;
    } else if (qpcMs(t - last) > limit) {
      return lost(HRESULT_FROM_WIN32(ERROR_TIMEOUT));
    }
    // Output goes on without the mic, but the host is told.
    if (r_ && c_ && !micLostSent_ && qpcMs(t - tLastPacket_) > kMicLossMs) micStopped(0);
  }
}

void Engine::addInterval(double ms) {
  const size_t i = std::min((size_t)(ms * 100), hist_.size() - 1);
  hist_[i]++;
  histCount_++;
  if (ms > st_.maxIntervalMs) st_.maxIntervalMs = ms;
  if (ms > 1.5 * periodMs_) {
    st_.late++;
    const int64_t miss = std::llround(ms / periodMs_) - 1;
    if (miss > 0) st_.missed += (uint64_t)miss;
    sh_->log(Ev::Late, (int64_t)st_.switches.load(), ms, periodMs_);
    sh_->notify(kOverload);
  }
}

double Engine::percentile(double q) const {
  uint64_t want = (uint64_t)std::ceil(q * (double)histCount_), sum = 0;
  for (size_t i = 0; i < hist_.size(); i++) if ((sum += hist_[i]) >= want && want) return (i + 0.5) / 100.0;
  return 0;
}

HRESULT Engine::write(int half) {
  uint8_t* b;
  HRESULT hr = r_->getBuffer(p_.frames, &b);
  if (SUCCEEDED(hr)) {
    if (half >= 0) {
      const int32_t* src[2] = {p_.out[0] ? out_[0][half] : nullptr, p_.out[1] ? out_[1][half] : nullptr};
      writeStereo(b, src, p_.frames, rInfo_.fmt, dither_);
    }
    hr = r_->releaseBuffer(p_.frames, half < 0);
  }
  if (SUCCEEDED(hr)) { writeFails_ = 0; written_ += p_.frames; return S_OK; }
  // The device may refuse one buffer after a missed deadline. That is a glitch, not a loss.
  if (hr == AUDCLNT_E_BUFFER_ERROR || hr == AUDCLNT_E_BUFFER_TOO_LARGE || hr == AUDCLNT_E_OUT_OF_ORDER ||
      hr == AUDCLNT_E_BUFFER_OPERATION_PENDING) {
    st_.writeErr++;
    sh_->log(Ev::WriteError, (int64_t)st_.switches.load(), (double)(uint32_t)hr);
    if (++writeFails_ < kMaxWriteFails) return S_FALSE;
  }
  return hr;
}

// Compares the device's own clock with what was written, to see delay beyond the buffer itself.
void Engine::measurePipeline() {
  if (pipeCount_ >= ARRAYSIZE(pipe_) || ++pipeSkip_ % 20) return;
  double f; int64_t q;
  if (FAILED(r_->clock(&f, &q))) { pipeCount_ = ARRAYSIZE(pipe_); return; }
  LARGE_INTEGER fr;
  QueryPerformanceFrequency(&fr);
  const double now = (double)qpcNow() * 1e7 / (double)fr.QuadPart;
  pipe_[pipeCount_++] = (double)written_ - (f + (now - (double)q) * 1e-7 * p_.rate);
  if (pipeCount_ == ARRAYSIZE(pipe_)) {
    std::sort(pipe_, pipe_ + ARRAYSIZE(pipe_));
    sh_->log(Ev::Pipeline, (int64_t)st_.switches.load(), pipe_[ARRAYSIZE(pipe_) / 2], p_.frames);
  }
}

Engine::End Engine::renderEvent(int64_t t) {
  const double iv = qpcMs(t - tLastRender_);
  tLastRender_ = t;
  events_++;

  if (c_ && micPackets_ && ageCount_ < ARRAYSIZE(ages_) && micSync_)
    ages_[ageCount_++] = qpcMs(t - tLastCapture_);

  if (preroll_) {
    // The device delivers its second event late. Send silence until the events are regular.
    steady_ = events_ > 1 && std::fabs(iv - periodMs_) < std::max(1.2, 0.2 * periodMs_) ? steady_ + 1 : 0;
    bool done = (events_ >= 4 && steady_ >= 2) || events_ >= kMaxPreroll;
    if (c_ && done) done = (micPackets_ >= 2 && ageCount_ >= 3) || qpcMs(t - tStart_) > kMicWaitMs;
    uint32_t chunks = 1;
    if (rInfo_.shared) {
      uint32_t pad = 0;
      const HRESULT hr = r_->padding(&pad);
      if (FAILED(hr)) return lost(hr);
      chunks = pad < rInfo_.period ? (rInfo_.period - pad + p_.frames - 1) / p_.frames : 0;
    }
    if (done) modeA_ = sh_->readyMode;
    for (uint32_t i = 0; i < chunks; i++) {
      // The host filled half 1 before start; it goes out just ahead of the first switch.
      const HRESULT hr = write(done && modeA_ && i + 1 == chunks ? 1 : -1);
      if (FAILED(hr)) return lost(hr);
    }
    if (done) {
      preroll_ = false;
      st_.prerollEvents = events_;
      sh_->log(Ev::Preroll, events_, qpcMs(t - tStart_), modeA_);
    }
    return End::Ok;
  }

  addInterval(iv);
  if (!rInfo_.shared) {
    measurePipeline();
    return cycle(t, blockMs_ - 0.6);
  }
  for (;;) {
    uint32_t pad = 0;
    const HRESULT hr = r_->padding(&pad);
    if (FAILED(hr)) return lost(hr);
    if (pad >= rInfo_.period) return End::Ok;
    const End e = cycle(t, periodMs_ - 1.0);
    if (e == End::Lost || stopRequested()) return e;
    if (writeFails_) return End::Ok;  // padding did not grow; wait for the next event
  }
}

// One buffer switch. Mode A (host uses outputReady): the block filled now is written now.
// Mode B: the block filled during the previous switch is written, then the host is called.
Engine::End Engine::cycle(int64_t t, double deadlineMs) {
  if (!modeA_ && sh_->readyMode) {
    modeA_ = true; readyMisses_ = 0;
    owed_ = false; owedCycles_ = 0;
    sh_->log(Ev::Mode, (int64_t)st_.switches.load(), 1);  // whoever set readyMode has sent kLatencyChanged
  }
  if (c_) readMic(t);

  if (!modeA_) {
    const HRESULT hr = write(1 - half_);
    if (FAILED(hr)) return lost(hr);
  }
  const uint32_t ready0 = sh_->readyCount;
  if (owed_ && ready0 != readyMark_) { owed_ = false; owedCycles_ = 0; }  // the late call came in between
  sh_->readyInCall = false;
  callHost();
  if (stopRequested()) return End::Ok;

  if (!modeA_) {
    if (sh_->fellBack) {
      readyStreak_ = sh_->readyCount != ready0 ? readyStreak_ + 1 : 0;
      if (readyStreak_ >= kReadyToRecover) {
        sh_->fellBack = false; readyStreak_ = 0;
        if (!sh_->readyMode.exchange(true)) sh_->notify(kLatencyChanged);
      }
    }
  } else {
    const auto isReady = [&] { return sh_->readyInCall || sh_->readyCount - ready0 > (owed_ ? 1u : 0u); };
    bool got = isReady();
    if (!got) {  // the host finishes on another thread
      LARGE_INTEGER due;
      due.QuadPart = -(LONGLONG)(std::max(0.0, deadlineMs - qpcMs(qpcNow() - t)) * 10000);
      SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE);
      HANDLE h[3] = {cmdEvent_, sh_->readyEvent, timer_};
      for (;;) {
        const DWORD w = WaitForMultipleObjects(3, h, FALSE, 100);
        got = isReady();
        if (stopRequested()) return End::Ok;
        if (got || w == WAIT_OBJECT_0 + 2 || w == WAIT_TIMEOUT || w == WAIT_FAILED) break;
      }
    }
    settleReady(got, ready0);
    const HRESULT hr = write(got ? half_ : -1);
    if (FAILED(hr)) return lost(hr);
    if (got) {
      readyMisses_ = 0;
    } else {
      st_.hostLate++;
      sh_->log(Ev::HostLate, (int64_t)st_.switches.load());
      sh_->notify(kOverload);
      if (++readyMisses_ >= kMissesToFallBack) {
        modeA_ = false; readyStreak_ = 0;
        sh_->fellBack = true; sh_->readyMode = false;
        sh_->log(Ev::Mode, (int64_t)st_.switches.load(), 0);
        sh_->notify(kLatencyChanged);
      }
    }
  }
  half_ ^= 1;
  return End::Ok;
}

// Keeps track of a late outputReady call. A call carries no block number, so a host that skipped one call altogether
// looks like one that is late: exactly one call per cycle, always counted for the block before. After kOwedCycles such
// cycles the debt is dropped, so that host is not shifted for good. A cycle without any call keeps the debt: the host is
// then most likely still busy with the late block, and its next call belongs to that one.
void Engine::settleReady(bool got, uint32_t ready0) {
  readyMark_ = sh_->readyCount;
  const uint32_t calls = readyMark_ - ready0;
  if (got || calls > (owed_ ? 1u : 0u)) { owed_ = false; owedCycles_ = 0; return; }  // the second case: just too late
  if (owed_ && calls) owedCycles_++;
  owed_ = owedCycles_ < kOwedCycles;
  if (!owed_) owedCycles_ = 0;
}

void Engine::callHost() {
  sh_->publish(pos_, tNs_);
  const int64_t t0 = qpcNow();
  const int64_t block = (int64_t)++st_.switches;
  if (p_.timeInfo) {
    ASIOTime a{};
    a.timeInfo.speed = 1.0;
    a.timeInfo.systemTime = {(ASIOUInt32)((uint64_t)tNs_ >> 32), (ASIOUInt32)tNs_};
    a.timeInfo.samplePosition = {(ASIOUInt32)((uint64_t)pos_ >> 32), (ASIOUInt32)pos_};
    a.timeInfo.sampleRate = p_.rate;
    a.timeInfo.flags = kSystemTimeValid | kSamplePositionValid | kSampleRateValid | kSpeedValid;
    p_.cb.bufferSwitchTimeInfo(&a, half_, ASIOTrue);
  } else {
    p_.cb.bufferSwitch(half_, ASIOTrue);
  }
  pos_ += p_.frames;
  const double ms = qpcMs(qpcNow() - t0);
  if (ms > st_.maxCallbackMs) st_.maxCallbackMs = ms;
  if (ms > blockMs_) {
    st_.hostOverrun++;
    sh_->log(Ev::HostOverrun, block, ms, blockMs_);
    sh_->notify(kOverload);
  }
}

void Engine::micStopped(double hr) {
  micLostSent_ = true;
  sh_->log(Ev::MicTimeout, (int64_t)st_.switches.load(), hr);
  sh_->micRunMs = micPackets_ ? (uint32_t)qpcMs(tLastPacket_ - tFirstPacket_) : 0;
  sh_->notify(micPackets_ ? kMicLost : kMicSilent);
}

bool Engine::drainMic(int64_t t) {
  for (;;) {
    const int16_t* d; uint32_t n; bool silent;
    const HRESULT hr = c_->nextPacket(&d, &n, &silent);
    if (hr == S_FALSE) return true;
    if (FAILED(hr)) {
      if (!r_) return false;
      if (!micLostSent_) micStopped((double)(uint32_t)hr);  // keep the output alive
      return true;
    }
    if (!micPackets_ || micLostSent_) tFirstPacket_ = t;
    tLastPacket_ = t;
    if (micLostSent_) { micLostSent_ = false; micReprime_ = true; }  // it came back by itself
    fifo_.push(silent ? nullptr : d, n);
    micPackets_++;
    c_->releasePacket(n);
  }
}

void Engine::readMic(int64_t t) {
  const uint32_t n = p_.frames;
  if (micSync_) {  // first switch: decide the reserve from the measured phase
    micSync_ = false;
    if (micPackets_) {
      const double cap = 1000.0 * cInfo_.period / p_.rate;
      std::sort(ages_, ages_ + ageCount_);
      const double age = ageCount_ ? ages_[ageCount_ / 2] : 0;
      st_.micAgeMs = age;
      const uint32_t e = std::max(rInfo_.period, cInfo_.period);
      if (rInfo_.shared || cInfo_.shared)  // blocks are read in bursts; a packet that has just arrived may be late next time
        reserve_ = {qpcMs(t - tLastCapture_) < 1.25 ? 2 * e : e + n, n};
      else
        reserve_ = decideReserve(age, cap, n, p_.frames * 1000 % p_.rate == 0, qpcMs(t - tLastCapture_) < cap / 2);
      sh_->log(Ev::MicPhase, 0, age, reserve_.keep);
    }
    fifo_.setLevel(reserve_.keep + n);
  } else if (micReprime_) {
    fifo_.setLevel(reserve_.keep + n);
  }
  micReprime_ = false;
  if (fifo_.pop(in_[half_], n) && !micLostSent_) {
    st_.micUnder++;
    sh_->log(Ev::MicUnder, (int64_t)st_.switches.load());
    reserve_.keep = std::max(reserve_.keep, n);
    reserve_.slack = 0;
    micReprime_ = true;
  }
  micMinLevel_ = std::min(micMinLevel_, fifo_.level());
  if (++micWindow_ * n >= p_.rate) {  // about once a second
    if (micMinLevel_ >= reserve_.keep + reserve_.slack + n) {
      fifo_.setLevel(reserve_.keep + reserve_.slack);
      st_.micOver++;
      sh_->log(Ev::MicOver, (int64_t)st_.switches.load(), micMinLevel_);
    }
    micWindow_ = 0;
    micMinLevel_ = UINT32_MAX;
  }
}

// Input-only operation: the capture event drives the host.
Engine::End Engine::captureEvent(int64_t) {
  if (preroll_) {
    if (micPackets_ < 3) return End::Ok;
    preroll_ = false;
    st_.prerollEvents = micPackets_;
    fifo_.setLevel(std::min(fifo_.level(), p_.frames));
  }
  while (fifo_.level() >= p_.frames) {
    fifo_.pop(in_[half_], p_.frames);
    callHost();
    if (stopRequested()) return End::Ok;
    half_ ^= 1;
  }
  return End::Ok;
}

std::string Engine::summary() const {
  char b[512];
  snprintf(b, sizeof b,
           "SUMMARY rate=%u frames=%u out=%d in=%d shared=%d bits=%d switches=%llu late=%llu missed=%llu hostLate=%llu "
           "hostOverrun=%llu micUnder=%llu micOver=%llu writeErr=%llu preroll=%u p50=%.2f p99=%.2f max=%.3f maxCallback=%.3f "
           "micAge=%.2f mode=%s",
           p_.rate, p_.frames, p_.out[0] || p_.out[1], p_.in, rInfo_.shared || cInfo_.shared,
           rInfo_.fmt == SampleFmt::Pcm24 ? 24 : rInfo_.fmt == SampleFmt::Pcm16 ? 16 : 32, st_.switches.load(), st_.late.load(),
           st_.missed.load(), st_.hostLate.load(), st_.hostOverrun.load(), st_.micUnder.load(), st_.micOver.load(),
           st_.writeErr.load(), st_.prerollEvents.load(), percentile(0.5), percentile(0.99), st_.maxIntervalMs.load(),
           st_.maxCallbackMs.load(), st_.micAgeMs.load(), sh_->readyMode ? "outputReady" : "delayed");
  return b;
}


