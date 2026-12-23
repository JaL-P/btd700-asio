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

// Everything that must not happen on the audio thread: messages to the host, device and config changes, log output.
#include <windows.h>
#include <process.h>
#include <algorithm>
#include "core.h"
#include "engine.h"
#include "log.h"
#include "repeats.h"

namespace {

constexpr ULONGLONG kStableMs = 10000;  // a stream that ran this long counts as healthy again

struct Worker {
  std::shared_ptr<Core> c;
  EngineShared& sh;
  StatusPublisher status;
  Repeats late, hostLate, hostOverrun, micUnder, micOver, writeError;
  explicit Worker(std::shared_ptr<Core> core) : c(std::move(core)), sh(*c->sh) {}

  // Returns the host's answer, or 0 if there is no host to ask.
  long message(long sel, long value = 0) {
    decltype(ASIOCallbacks::asioMessage) fn;
    {
      std::lock_guard g(c->cbM);
      if (!c->cbValid || !c->cb.asioMessage || c->quit) return 0;
      fn = c->cb.asioMessage;
      c->inHostCall = true;
    }
    const long r = fn(sel, value, nullptr, nullptr);
    { std::lock_guard g(c->cbM); c->inHostCall = false; }
    c->cbCv.notify_all();
    return r;
  }
  bool tell(long sel, const char* what) {
    if (!message(kAsioSelectorSupported, sel)) {
      logf(LogLevel::Debug, "the host does not support %s", what);
      return false;
    }
    logf(LogLevel::Info, "asking the host: %s", what);
    message(sel);
    return true;
  }
  void reset(const char* why) {
    logf(LogLevel::Info, "host reset wanted: %s", why);
    if (!tell(kAsioResetRequest, "reset")) logf(LogLevel::Error, "the host does not accept reset requests; restart its audio by hand");
  }

  void publishStatus() {
    StreamStatus s;
    std::shared_ptr<Engine> e;
    { std::lock_guard g(c->st); s = c->stream; e = c->engine.lock(); }
    if (!e) { status.clear(); return; }
    // The host shows whether it uses outputReady only once it runs, which changes the delay.
    if (s.hasOut) s.outLatency = (s.sharedOut || s.sharedIn ? s.period + s.frames : s.frames) + (sh.readyMode ? 0 : s.frames) + kUsbPipelineFrames;
    const Stats& st = e->stats();
    s.running = e->running();
    s.late = st.late;
    s.dropouts = st.missed + st.hostLate + st.writeErr;
    status.publish(s);
  }

  bool streaming() {
    std::lock_guard g(c->st);
    const auto e = c->engine.lock();
    return e && e->running();
  }

  void drainLog(bool ended) {
    LogRec r;
    while (sh.popLog(r)) {
      const long long b = r.block;
      switch (r.ev) {
        case Ev::Late: late.add(b, r.a, r.b); break;
        case Ev::HostLate: hostLate.add(b, r.a, r.b); break;
        case Ev::HostOverrun: hostOverrun.add(b, r.a, r.b); break;
        case Ev::MicUnder: micUnder.add(b, r.a, r.b); break;
        case Ev::MicOver: micOver.add(b, r.a, r.b); break;
        case Ev::WriteError: writeError.add(b, r.a, r.b); break;
        case Ev::MicPhase: logf(LogLevel::Info, "mic packets arrive %.2f ms before the output event, reserve %.0f samples", r.a, r.b); break;
        case Ev::MicTimeout: logf(LogLevel::Error, "block %lld: the microphone stopped (0x%08X); output continues", b, (unsigned)r.a); break;
        case Ev::Mode: logf(LogLevel::Info, "block %lld: the host %s outputReady", b, r.a != 0 ? "uses" : "stopped using"); break;
        case Ev::Lost: logf(LogLevel::Error, "block %lld: the stream stopped (0x%08X), last event %.0f ms ago", b, (unsigned)r.a, r.b); break;
        case Ev::Pipeline: logf(LogLevel::Info, "device clock: a new block starts to play %.0f samples after its event (buffer %.0f)", r.a, r.b); break;
        case Ev::Preroll: logf(LogLevel::Info, "running after %lld start-up events (%.1f ms)%s", b, r.a, r.b != 0 ? ", host uses outputReady" : ""); break;
      }
    }
    const ULONGLONG now = GetTickCount64();
    const auto write = [&](Repeats& e, auto text) {
      if (!e.due(now, ended)) return;
      char what[120];
      text(what, e);
      if (e.count == 1) logf(LogLevel::Info, "block %lld: %s", (long long)e.first, what);
      else logf(LogLevel::Info, "blocks %lld to %lld: %u times: %s", (long long)e.first, (long long)e.last, e.count, what);
      e.written(now, ended);
    };
    using Text = char[120];
    write(late, [](Text& t, const Repeats& e) { _snprintf_s(t, _TRUNCATE, "event after %s%.2f ms instead of %.2f", e.count > 1 ? "up to " : "", e.worst, e.limit); });
    write(hostLate, [](Text& t, const Repeats&) { strcpy_s(t, "the host was not ready in time, sent silence"); });
    write(hostOverrun, [](Text& t, const Repeats& e) { _snprintf_s(t, _TRUNCATE, "the host took %s%.2f ms of %.2f", e.count > 1 ? "up to " : "", e.worst, e.limit); });
    write(micUnder, [](Text& t, const Repeats&) { strcpy_s(t, "mic data was late, added one block of reserve"); });
    write(micOver, [](Text& t, const Repeats& e) { _snprintf_s(t, _TRUNCATE, "dropped surplus mic data (%s%.0f samples waiting)", e.count > 1 ? "up to " : "", e.worst); });
    write(writeError, [](Text& t, const Repeats& e) { _snprintf_s(t, _TRUNCATE, "the device refused a buffer (0x%08X)", (unsigned)e.worst); });
    if (const uint32_t d = sh.dropped.exchange(0)) logf(LogLevel::Info, "%u stream messages lost", d);
  }

  void run() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    tidyLogs();
    {
      auto shp = c->sh;
      auto watch = c->plat->watch([shp](bool format) { shp->notify(format ? kFormatChanged : kEndpointChanged); });
      HANDLE dir = FindFirstChangeNotificationW(dataDir().c_str(), FALSE, FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME);
      const bool haveDir = dir != INVALID_HANDLE_VALUE;
      HANDLE h[2] = {sh.workerEvent, dir};

      // Recovery after a loss. sh.lossActive stays set until createBuffers or start succeeds; while it is set, a failed
      // attempt (kOpenFailed) puts us back to waiting. Requests are spaced 0, 1, 2, 4 .. 30 s apart, so an output that is
      // listed as active but does not stream cannot cause a tight reset loop.
      bool waiting = false, sentLate = false, wasActive = false;
      ULONGLONG tReset = 0, delay = 0;
      bool micResetUsed = false;
      ULONGLONG tLost = 0, tPoll = 0, tChange = 0, tOverload = 0, tConfig = 0;
      bool micWas = false;
      { std::lock_guard g(c->st); micWas = c->dev.capture.active(); }

      while (!c->quit) {
        const DWORD w = WaitForMultipleObjects(haveDir ? 2 : 1, h, FALSE,
                                               tChange || tConfig ? 50 : waiting || c->hasBuffers ? 250 : INFINITE);
        if (c->quit) break;
        if (w == WAIT_OBJECT_0 + 1) { FindNextChangeNotification(dir); tConfig = GetTickCount64(); }
        drainLog(!streaming());
        publishStatus();
        const uint32_t f = sh.flags.exchange(0);
        const ULONGLONG now = GetTickCount64();

        if ((f & kLost) && sh.lossActive) {
          waiting = true; sentLate = false; tLost = now; tPoll = 0;
          if (now - tReset >= delay + kStableMs) delay = 0;  // it had been running well
          const Devices d = c->rediscover();
          wasActive = d.render.active();
          const std::string msg = d.render.active() ? "BTD 700 stopped responding. The driver has asked the host to restart it."
                                                    : describeProblem(false, d.render.state, {});
          c->setError(msg);
          logf(LogLevel::Error, "%s", msg.c_str());
        }
        if (f & kEndpointChanged) { tChange = now; tPoll = 0; }
        if ((f & kOpenFailed) && sh.lossActive && !waiting) {
          logf(LogLevel::Info, "the host could not restart after the loss; waiting for the output");
          waiting = true; tPoll = 0;
          sentLate = true;  // the host has just been told by the error
        }
        if (waiting && !sh.lossActive) waiting = false;  // the host already recovered by itself
        if (waiting && (now - tPoll >= 1000 || (wasActive && now - tReset >= delay))) {
          tPoll = now;
          const bool active = c->rediscover().render.active();
          if (active && !wasActive) delay = std::min<ULONGLONG>(delay, 1000);  // it came back: no need for a long delay
          wasActive = active;
          if (active) {
            if (now - tReset >= delay) {
              waiting = false;
              delay = delay ? std::min<ULONGLONG>(delay * 2, 30000) : 1000;
              reset("the output is available again after a loss");
              tReset = GetTickCount64();
            }
          } else if (!sentLate && now - tLost >= 1000) {
            sentLate = true;
            reset("the output is gone");
          }
        }
        if (tChange && now - tChange >= 200) {
          tChange = 0;
          const bool mic = c->rediscover().capture.active();
          bool want;
          { std::lock_guard g(c->st); want = c->cfg.enableMic; }
          if (mic != micWas) micResetUsed = false;
          if (mic != micWas && want && c->hasBuffers && !waiting) reset("the microphone appeared or disappeared");
          micWas = mic;
        }
        if (tConfig && now - tConfig >= 200) {
          tConfig = 0;
          const Config n = loadConfig();
          bool changed;
          { std::lock_guard g(c->st); changed = !(n == c->cfg); c->cfg = n; }
          if (changed) {
            logf(LogLevel::Info, "settings changed");
            const bool active = c->rediscover().render.active();
            if (c->hasBuffers) {
              if (!active) sh.lossActive = true;  // the host cannot reopen now, so ask again once the output is there
              waiting = !active;
              if (waiting) { sentLate = true; wasActive = false; tPoll = now; }
              reset("settings changed");
            }
          }
        }
        if ((f & kFormatChanged) && c->hasBuffers && c->usesShared) reset("the Windows format or exclusive-mode setting changed");
        if (f & (kMicLost | kMicSilent)) {
          // Only a mic that did deliver is worth interrupting playback for, and only once until it has run stably again.
          if (sh.micRunMs >= kStableMs) micResetUsed = false;
          const bool ask = (f & kMicLost) && !micResetUsed;
          c->setError("The BTD 700 microphone delivers no data. Playback continues without it.");
          logf(LogLevel::Error, "the microphone %s; playback continues%s", f & kMicLost ? "stopped delivering data" : "has not delivered any data",
               ask ? "" : ", no reset requested");
          if (ask) { micResetUsed = true; reset("the microphone stopped"); }
        }
        if (f & kResetWanted) reset("sample rate change");
        if (f & kLatencyChanged) tell(kAsioLatenciesChanged, "latencies changed");
        if ((f & kOverload) && now - tOverload >= 1000) { tOverload = now; tell(kAsioOverload, "overload"); }
      }
      drainLog(true);
      if (haveDir) FindCloseChangeNotification(dir);
    }
    CoUninitialize();
  }
};

unsigned __stdcall thunk(void* p) {
  std::unique_ptr<std::shared_ptr<Core>> core((std::shared_ptr<Core>*)p);
  Worker(*core).run();
  return 0;  // the CRT holds a reference on this module until the thread has ended
}
}  // namespace

HANDLE startWorker(const std::shared_ptr<Core>& core) {
  auto* p = new std::shared_ptr<Core>(core);
  HANDLE h = (HANDLE)_beginthreadex(nullptr, 0, thunk, p, 0, nullptr);
  if (!h) delete p;
  return h;
}

void stopWorker(Core& c, HANDLE thread) {
  c.quit = true;
  SetEvent(c.sh->workerEvent);
  bool inCall;
  { std::lock_guard g(c.cbM); c.cbValid = false; inCall = c.inHostCall; }
  if (!thread) return;
  // A host may release the driver from inside our reset request, possibly on another thread: do not wait then.
  if (!inCall && GetThreadId(thread) != GetCurrentThreadId()) WaitForSingleObject(thread, 1000);
  CloseHandle(thread);
}
