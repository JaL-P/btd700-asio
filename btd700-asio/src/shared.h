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

// State shared between the host's threads, the audio thread and the worker. Lock-free.
#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>

inline int64_t qpcNow() { LARGE_INTEGER v; QueryPerformanceCounter(&v); return v.QuadPart; }
inline double qpcMs(int64_t d) {
  static const double k = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1000.0 / (double)f.QuadPart; }();
  return (double)d * k;
}

enum WorkerFlag : uint32_t {
  kLost = 1, kEndpointChanged = 2, kFormatChanged = 4, kLatencyChanged = 8, kOverload = 16, kResetWanted = 32, kMicLost = 64,
  kMicSilent = 128,    // the microphone has not delivered anything in this run
  kOpenFailed = 256,   // createBuffers or start found the device absent or busy while a loss was being handled
};

enum class Ev { Late, HostLate, HostOverrun, MicUnder, MicOver, MicPhase, MicTimeout, Mode, Lost, WriteError, Pipeline, Preroll };
struct LogRec { Ev ev; int64_t block; double a, b; };

struct EngineShared {
  // outputReady
  std::atomic<uint32_t> readyCount{0};
  std::atomic<bool> readyMode{false};  // the host reports finished buffers with outputReady
  std::atomic<bool> fellBack{false};   // it stopped doing so; needs proof before it is trusted again
  HANDLE readyEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bool readyInCall = false;            // audio thread only: outputReady came from inside bufferSwitch, so it means this block
  std::atomic<DWORD> audioTid{0};      // outlives the engine, so any thread may compare against it
  bool onAudioThread() const { return audioTid == GetCurrentThreadId(); }
  // worker
  std::atomic<bool> lossActive{false};   // a loss that no successful createBuffers or start has settled yet
  std::atomic<uint32_t> micRunMs{0};     // how long the microphone had delivered data before kMicLost
  std::atomic<uint32_t> flags{0};
  HANDLE workerEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  // sample position (seqlock with one writer)
  std::atomic<uint32_t> seq{0};
  std::atomic<int64_t> pos{0}, posNs{0};
  std::atomic<bool> posValid{false};
  // log ring, audio thread -> worker
  static constexpr uint32_t kRing = 256;
  LogRec ring[kRing];
  std::atomic<uint32_t> head{0}, tail{0}, dropped{0};

  EngineShared() = default;
  EngineShared(const EngineShared&) = delete;
  ~EngineShared() { CloseHandle(readyEvent); CloseHandle(workerEvent); }

  void notify(uint32_t f) { flags.fetch_or(f); SetEvent(workerEvent); }
  void publish(int64_t p, int64_t ns) {
    seq.fetch_add(1);
    pos.store(p); posNs.store(ns);
    seq.fetch_add(1);
    posValid.store(true);
  }
  bool position(int64_t& p, int64_t& ns) const {
    if (!posValid.load()) return false;
    for (;;) {
      const uint32_t a = seq.load();
      p = pos.load(); ns = posNs.load();
      if (!(a & 1) && seq.load() == a) return true;
      YieldProcessor();
    }
  }
  void log(Ev e, int64_t block, double a = 0, double b = 0) {
    const uint32_t h = head.load(std::memory_order_relaxed);
    if (h - tail.load(std::memory_order_acquire) >= kRing) { dropped++; return; }
    ring[h % kRing] = {e, block, a, b};
    head.store(h + 1, std::memory_order_release);
  }
  bool popLog(LogRec& r) {
    const uint32_t t = tail.load(std::memory_order_relaxed);
    if (t == head.load(std::memory_order_acquire)) return false;
    r = ring[t % kRing];
    tail.store(t + 1, std::memory_order_release);
    return true;
  }
};


