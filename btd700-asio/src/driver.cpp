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

#include "driver.h"
#include <cstdio>
#include "guids.h"
#include "log.h"
#include "panel.h"

std::atomic<long> g_objects{0};

Btd700Asio::Btd700Asio(std::shared_ptr<IPlatform> p) : core_(std::make_shared<Core>(std::move(p))) { g_objects++; }

Btd700Asio::~Btd700Asio() {
  if (eng_ && eng_->onAudioThread()) eng_->detach();  // released from inside a callback: the thread cleans up
  else if (eng_) eng_->close();
  live_ = nullptr;
  stopWorker(*core_, worker_);
  if (init_) logf(LogLevel::Info, "driver released");
  g_objects--;
}

STDMETHODIMP Btd700Asio::QueryInterface(REFIID r, void** p) {
  if (!p) return E_POINTER;
  if (r == IID_IUnknown || r == CLSID_Btd700Asio) {  // ASIO hosts ask for the CLSID as if it were an interface
    *p = static_cast<IASIO*>(this);
    AddRef();
    return S_OK;
  }
  *p = nullptr;
  return E_NOINTERFACE;
}
STDMETHODIMP_(ULONG) Btd700Asio::AddRef() { return ++refs_; }
STDMETHODIMP_(ULONG) Btd700Asio::Release() {
  const ULONG n = --refs_;
  if (!n) delete this;
  return n;
}

ASIOError Btd700Asio::fail(ASIOError e, const std::string& msg) {
  core_->setError(msg);
  logf(LogLevel::Error, "%s", msg.c_str());
  return e;
}

ASIOError Btd700Asio::openFailed(const OpenError& e, bool capture) {
  const Devices d = core_->rediscover();  // the state may explain the failure
  const EpState st = capture ? d.capture.state : d.render.state;
  const std::string msg = describeProblem(capture, st, e);
  logf(LogLevel::Error, "open failed: 0x%08X, endpoint state %d", (unsigned)e.hr, (int)st);
  const bool absent = st != EpState::Active || e.hr == AUDCLNT_E_DEVICE_IN_USE || e.hr == AUDCLNT_E_DEVICE_INVALIDATED;
  if (absent) recoveryFailed();
  return fail(absent ? ASE_NotPresent : ASE_HWMalfunction, msg);
}

void Btd700Asio::recoveryFailed() {
  if (core_->sh->lossActive) core_->sh->notify(kOpenFailed);
}

bool Btd700Asio::takeSnapshot() {
  const StreamInfo ri = eng_->renderInfo(), ci = eng_->captureInfo();
  const uint32_t period = std::max(ri.period, ci.period);
  const bool shared = ri.shared || ci.shared;
  const bool changed = period_.exchange(period) != period;
  core_->usesShared = shared;
  sharedOut_ = ri.shared; sharedIn_ = ci.shared;
  return (shared_.exchange(shared) != shared) || changed;
}

Grid Btd700Asio::grid(uint32_t rate) {
  std::lock_guard g(core_->st);
  return gridFor(rate, core_->dev.minPeriod, core_->cfg.preferredFrames);
}
int Btd700Asio::inputs(uint32_t rate) {
  std::lock_guard g(core_->st);
  return core_->cfg.enableMic && core_->dev.capture.active() && rate == 48000 ? 1 : 0;
}
int Btd700Asio::outputs() {
  std::lock_guard g(core_->st);
  return core_->dev.render.active() ? 2 : 0;
}

// Takes over the SampleRate setting when it is new, so that it does not undo a rate the host chose. Needs ctl_ and no buffers.
void Btd700Asio::applyDefaultRate() {
  std::lock_guard g(core_->st);
  const uint32_t want = (uint32_t)core_->cfg.sampleRate;
  if (want == defaultRate_) return;
  defaultRate_ = want;
  const int i = rateIndex(want);
  if (i < 0 || !core_->dev.rateOk[i]) {
    logf(LogLevel::Error, "the default sample rate %u is not available, staying at %u", want, rate_.load());
    return;
  }
  rate_ = want;
  logf(LogLevel::Info, "default sample rate %u", want);
}

ASIOBool Btd700Asio::init(void* sysHandle) try {
  std::lock_guard g(ctl_);
  hwnd_ = (HWND)sysHandle;
  if (init_ && eng_) return ASIOTrue;
  ensureConfigFile();
  const Config cfg = loadConfig();
  const Devices d = core_->plat->discover(cfg, L"");
  { std::lock_guard s(core_->st); core_->cfg = cfg; core_->dev = d; core_->error.clear(); }
  wchar_t exe[MAX_PATH] = L"";
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  logf(LogLevel::Info, "init for %s: output '%s' state %d, microphone '%s' state %d (%s)", narrow(exe).c_str(),
       narrow(d.render.name).c_str(), (int)d.render.state, narrow(d.capture.name).c_str(), (int)d.capture.state,
       cfg.enableMic ? "offered" : "switched off in the settings");
  if (!d.render.active() && !(cfg.enableMic && d.capture.active())) {
    fail(ASE_NotPresent, describeProblem(false, d.render.state, {}));
    return ASIOFalse;
  }
  applyDefaultRate();
  if (!worker_) worker_ = startWorker(core_);
  init_ = true;
  return ASIOTrue;
} catch (const std::exception&) {  // out of memory; nothing may escape into the host
  return ASIOFalse;
}

void Btd700Asio::getDriverName(char* n) { if (n) strcpy_s(n, 32, kDriverName); }
ASIOInt32 Btd700Asio::getDriverVersion() { return kDriverVersion; }
void Btd700Asio::getErrorMessage(char* s) {
  if (!s) return;
  std::lock_guard g(core_->st);
  strncpy_s(s, 124, core_->error.c_str(), _TRUNCATE);
}

ASIOError Btd700Asio::getChannels(ASIOInt32* in, ASIOInt32* out) {
  if (!in || !out) return ASE_InvalidParameter;
  *in = *out = 0;
  if (!init_) return ASE_NotPresent;
  *in = inputs(rate_);
  *out = outputs();
  return *in || *out ? ASE_OK : ASE_NotPresent;
}

ASIOError Btd700Asio::getLatencies(ASIOInt32* in, ASIOInt32* out) {
  if (!in || !out) return ASE_InvalidParameter;
  *in = *out = 0;
  if (!init_) return ASE_NotPresent;
  uint32_t n = frames_, e = period_;
  bool hasIn = hasIn_, hasOut = hasOut_, sh = shared_;
  if (!n) { n = e = (uint32_t)grid(rate_).preferred; hasIn = inputs(rate_) > 0; hasOut = true; sh = false; }
  // PC side only. The Bluetooth link adds much more and cannot be measured here.
  if (hasOut) *out = (ASIOInt32)((sh ? e + n : n) + (core_->sh->readyMode ? 0 : n) + kUsbPipelineFrames);
  if (hasIn) *in = (ASIOInt32)(sh ? 2 * n + 2 * e : 2 * n);
  return ASE_OK;
}

ASIOError Btd700Asio::getBufferSize(ASIOInt32* mn, ASIOInt32* mx, ASIOInt32* pref, ASIOInt32* gran) {
  if (!mn || !mx || !pref || !gran) return ASE_InvalidParameter;
  if (!init_) return ASE_NotPresent;
  const Grid g = grid(rate_);
  *mn = g.min; *mx = g.max; *pref = g.preferred; *gran = g.step;
  return ASE_OK;
}

ASIOError Btd700Asio::canSampleRate(ASIOSampleRate r) {
  if (!init_) return ASE_NotPresent;
  const int i = rateIndex(r);
  std::lock_guard g(core_->st);
  if (i < 0 || !core_->dev.rateOk[i]) return ASE_NoClock;
  return core_->dev.render.active() || r == 48000 ? ASE_OK : ASE_NoClock;
}

ASIOError Btd700Asio::getSampleRate(ASIOSampleRate* r) {
  if (!r) return ASE_InvalidParameter;
  if (!init_) return ASE_NotPresent;
  *r = rate_;
  return ASE_OK;
}

ASIOError Btd700Asio::setSampleRate(ASIOSampleRate r) {
  if (!init_) return ASE_NotPresent;
  if (r == 0) return fail(ASE_NoClock, "The BTD 700 has no external clock.");
  if (canSampleRate(r) != ASE_OK) return fail(ASE_NoClock, "The BTD 700 supports 44100, 48000 and 96000 Hz only.");
  const uint32_t n = (uint32_t)r;
  if (n == rate_) { pendingRate_ = 0; return ASE_OK; }
  std::unique_lock l(ctl_, std::try_to_lock);
  if (l && !eng_) {
    rate_ = n;
    logf(LogLevel::Info, "sample rate %u", n);
    return ASE_OK;
  }
  if (l && !eng_->running() && !hasIn_ && sizeValid(grid(n), (ASIOInt32)frames_)) {
    eng_->setRate(n);  // buffers exist but nothing runs: the next start opens the device at the new rate
    rate_ = n;
    publishStream();
    logf(LogLevel::Info, "sample rate %u for the existing buffers", n);
    return ASE_OK;
  }
  // The running stream keeps its rate until the host has re-created the buffers.
  pendingRate_ = n;
  core_->sh->notify(kResetWanted);
  logf(LogLevel::Info, "sample rate %u wanted while buffers are in use", n);
  return ASE_OK;
}

ASIOError Btd700Asio::getClockSources(ASIOClockSource* c, ASIOInt32* n) {
  if (!c || !n || *n < 1) return ASE_InvalidParameter;
  if (!init_) return ASE_NotPresent;
  *n = 1;
  c[0] = {};
  c[0].index = 0; c[0].associatedChannel = -1; c[0].associatedGroup = -1; c[0].isCurrentSource = ASIOTrue;
  strcpy_s(c[0].name, "Internal");
  return ASE_OK;
}
ASIOError Btd700Asio::setClockSource(ASIOInt32 ref) { return !init_ ? ASE_NotPresent : ref == 0 ? ASE_OK : ASE_InvalidParameter; }

ASIOError Btd700Asio::getSamplePosition(ASIOSamples* p, ASIOTimeStamp* t) {
  if (!p || !t) return ASE_InvalidParameter;
  if (!init_) return ASE_NotPresent;
  int64_t s, ns;
  if (!core_->sh->position(s, ns)) return ASE_SPNotAdvancing;
  *p = {(ASIOUInt32)((uint64_t)s >> 32), (ASIOUInt32)s};
  *t = {(ASIOUInt32)((uint64_t)ns >> 32), (ASIOUInt32)ns};
  return ASE_OK;
}

ASIOError Btd700Asio::getChannelInfo(ASIOChannelInfo* i) {
  if (!i) return ASE_InvalidParameter;
  if (!init_) return ASE_NotPresent;
  const bool in = i->isInput != 0;
  if (i->channel < 0 || i->channel >= (in ? (frames_ && hasIn_ ? 1 : inputs(rate_)) : 2)) return ASE_InvalidParameter;
  i->type = ASIOSTInt32LSB;
  i->channelGroup = 0;
  i->isActive = (active_ >> (in ? 2 : i->channel)) & 1 ? ASIOTrue : ASIOFalse;
  strcpy_s(i->name, in ? "Mic" : i->channel == 0 ? "Left" : "Right");
  return ASE_OK;
}

ASIOError Btd700Asio::createBuffers(ASIOBufferInfo* b, ASIOInt32 n, ASIOInt32 size, ASIOCallbacks* cb) try {
  if (!init_) return ASE_NotPresent;
  if (onAudioThread()) return ASE_InvalidMode;
  if (!b || !cb || n < 1 || !cb->bufferSwitch) return fail(ASE_InvalidParameter, "createBuffers was called with invalid arguments.");
  // Ask before taking any lock: the host may call back into the driver.
  const bool timeInfo = cb->asioMessage && cb->bufferSwitchTimeInfo && cb->asioMessage(kAsioSupportsTimeInfo, 0, nullptr, nullptr) == 1;

  std::lock_guard g(ctl_);
  if (eng_) return fail(ASE_InvalidMode, "Buffers already exist. The host must dispose them first.");
  EngineParams p;
  p.rate = rate_;
  p.frames = (uint32_t)size;
  p.cb = *cb;
  p.timeInfo = timeInfo;

  const Grid gr = grid(p.rate);
  if (!sizeValid(gr, size)) {
    char m[124];
    if (size < gr.min) snprintf(m, sizeof m, "Buffer size %d is too small. The BTD 700 needs at least %d samples at %u Hz.", size, gr.min, p.rate);
    else snprintf(m, sizeof m, "Buffer size %d is not possible. Use %d to %d in steps of %d.", size, gr.min, gr.max, gr.step);
    return fail(ASE_InvalidMode, m);
  }

  Config cfg;
  { std::lock_guard s(core_->st); cfg = core_->cfg; }
  const Devices d = core_->rediscover();

  for (ASIOInt32 i = 0; i < n; i++) {
    const bool in = b[i].isInput != 0;
    const ASIOInt32 ch = b[i].channelNum;
    if (in && !cfg.enableMic) return fail(ASE_InvalidParameter, "The microphone is switched off. Set EnableMic=1 in the driver's control panel.");
    if (in && p.rate != 48000) return fail(ASE_InvalidParameter, "The BTD 700 microphone works at 48000 Hz only.");
    bool dup = ch >= 0 && ch < 2 && (in ? p.in : p.out[ch]);
    if (ch < 0 || ch >= (in ? 1 : 2) || dup) return fail(ASE_InvalidParameter, "createBuffers was called with an invalid channel.");
    if (in) p.in = true; else p.out[ch] = true;
  }
  const bool wantOut = p.out[0] || p.out[1];
  if ((wantOut && !d.render.active()) || (p.in && !d.capture.active())) recoveryFailed();
  if (wantOut && !d.render.active()) return fail(ASE_NotPresent, describeProblem(false, d.render.state, {}));
  if (p.in && !d.capture.active()) return fail(ASE_NotPresent, describeProblem(true, d.capture.state, {}));

  std::shared_ptr<Engine> e;
  OpenError err;
  bool failedCapture = false;
  HRESULT hr;
  try {
    e = std::make_shared<Engine>(core_->sh, core_->plat->makeBackend(d, cfg), p);
    hr = e->open(err, failedCapture);
  } catch (const std::bad_alloc&) {
    return fail(ASE_NoMemory, "Not enough memory for the audio buffers.");
  }
  if (FAILED(hr)) {
    e->close();
    return openFailed(err, failedCapture);
  }

  for (ASIOInt32 i = 0; i < n; i++)
    for (int h = 0; h < 2; h++) b[i].buffers[h] = e->buffer(b[i].isInput != 0, b[i].channelNum, h);
  core_->sh->lossActive = false;
  // These concern the previous stream; the host reads the latencies after createBuffers anyway.
  core_->sh->flags.fetch_and(~(uint32_t)(kLost | kMicLost | kMicSilent | kResetWanted | kLatencyChanged | kOpenFailed));
  { std::lock_guard c(core_->cbM); core_->cb = *cb; core_->cbValid = true; }
  live_ = e.get();
  eng_ = std::move(e);
  takeSnapshot();
  hasIn_ = p.in; hasOut_ = wantOut;
  active_ = (p.out[0] ? 1u : 0u) | (p.out[1] ? 2u : 0u) | (p.in ? 4u : 0u);
  frames_ = p.frames;
  { std::lock_guard s(core_->st); core_->inUse = d.render.id; }
  core_->hasBuffers = true;
  publishStream();
  core_->setError("");
  logf(LogLevel::Info, "buffers created: %u samples (%.2f ms) at %u Hz, outputs %d, microphone %s, host %s time info", p.frames,
       1000.0 * p.frames / p.rate, p.rate, (int)p.out[0] + (int)p.out[1], p.in ? "open" : "not opened", timeInfo ? "uses" : "does not use");
  return ASE_OK;
} catch (const std::exception&) {
  return ASE_NoMemory;
}

void Btd700Asio::publishStream() {
  ASIOInt32 in = 0, out = 0;
  getLatencies(&in, &out);
  StreamStatus s;
  s.rate = rate_; s.frames = frames_; s.period = period_;
  s.hasOut = hasOut_; s.sharedOut = sharedOut_; s.sharedIn = sharedIn_;
  s.outLatency = (uint32_t)out;
  { std::lock_guard g(core_->st); core_->stream = s; core_->engine = eng_; }
  SetEvent(core_->sh->workerEvent);
}

void Btd700Asio::disposeLocked() {
  const bool ran = eng_->running();
  eng_->close();
  if (ran) logf(LogLevel::Info, "%s", eng_->summary().c_str());
  live_ = nullptr;
  active_ = 0;
  eng_.reset();
  core_->hasBuffers = false;
  { std::lock_guard s(core_->st); core_->inUse.clear(); core_->engine.reset(); }
  SetEvent(core_->sh->workerEvent);
  frames_ = 0;
  if (const uint32_t r = pendingRate_.exchange(0)) rate_ = r;
  applyDefaultRate();
  // Give a message that is on its way to the host a moment to finish. Waiting longer could deadlock a host
  // that disposes from inside our reset request.
  std::unique_lock l(core_->cbM);
  if (core_->inHostCall && !(worker_ && GetThreadId(worker_) == GetCurrentThreadId()))
    core_->cbCv.wait_for(l, std::chrono::milliseconds(300), [&] { return !core_->inHostCall; });
}

ASIOError Btd700Asio::disposeBuffers() {
  if (!init_) return ASE_NotPresent;
  if (onAudioThread()) return ASE_InvalidMode;
  std::lock_guard g(ctl_);
  if (!eng_) return ASE_OK;
  disposeLocked();
  logf(LogLevel::Info, "buffers disposed");
  return ASE_OK;
}

ASIOError Btd700Asio::start() {
  if (!init_) return ASE_NotPresent;
  if (onAudioThread()) return ASE_InvalidMode;
  std::lock_guard g(ctl_);
  if (!eng_) return fail(ASE_InvalidMode, "start was called before createBuffers.");
  if (eng_->running()) return ASE_InvalidMode;
  OpenError err;
  bool failedCapture = false;
  // This start settles an earlier loss. Clear it first: a loss that follows at once is a new one and must not be missed.
  core_->sh->flags.fetch_and(~(uint32_t)kLost);
  core_->sh->lossActive = false;
  if (FAILED(eng_->start(err, failedCapture))) {
    core_->sh->lossActive = true;  // the host has buffers and wants to play, so ask it again once the device is back
    return openFailed(err, failedCapture);
  }
  // The streams may have been reopened in another mode or at another rate.
  if (takeSnapshot()) core_->sh->notify(kLatencyChanged);
  publishStream();
  core_->setError("");
  logf(LogLevel::Info, "started");
  return ASE_OK;
}

ASIOError Btd700Asio::stop() {
  if (!init_) return ASE_NotPresent;
  if (onAudioThread()) {  // ends when the callback returns
    if (Engine* e = live_) e->stopFromCallback();
    return ASE_OK;
  }
  std::lock_guard g(ctl_);
  if (!eng_) return ASE_InvalidMode;
  const bool ran = eng_->running();
  eng_->stop();
  SetEvent(core_->sh->workerEvent);
  if (ran) logf(LogLevel::Info, "%s", eng_->summary().c_str());
  return ASE_OK;
}

ASIOError Btd700Asio::controlPanel() {
  PanelStatus s;
  { std::lock_guard g(core_->st); s.cfg = core_->cfg; s.dev = core_->dev; s.error = core_->error; }
  s.rate = rate_;
  s.grid = grid(s.rate);
  showPanel(hwnd_, s);  // saving changes the config file, which the worker notices
  return ASE_OK;
}

ASIOError Btd700Asio::future(ASIOInt32 sel, void*) {
  switch (sel) {
    case kAsioCanTimeInfo: return ASE_SUCCESS;
    case kAsioCanReportOverload: return ASE_SUCCESS;
    default: return ASE_InvalidParameter;
  }
}

ASIOError Btd700Asio::outputReady() {
  EngineShared& s = *core_->sh;
  if (s.onAudioThread()) s.readyInCall = true;
  s.readyCount++;
  if (!s.fellBack && !s.readyMode.exchange(true)) s.notify(kLatencyChanged);
  SetEvent(s.readyEvent);
  return ASE_OK;
}
