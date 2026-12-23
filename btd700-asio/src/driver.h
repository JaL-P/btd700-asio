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

// The COM object with the ASIO interface.
#pragma once
#include <memory>
#include <mutex>
#include "core.h"
#include "engine.h"
#include "sizes.h"

extern std::atomic<long> g_objects;

class Btd700Asio final : public IASIO {
 public:
  explicit Btd700Asio(std::shared_ptr<IPlatform> p);

  STDMETHODIMP QueryInterface(REFIID r, void** p) override;
  STDMETHODIMP_(ULONG) AddRef() override;
  STDMETHODIMP_(ULONG) Release() override;

  ASIOBool init(void* sysHandle) override;
  void getDriverName(char* name) override;
  ASIOInt32 getDriverVersion() override;
  void getErrorMessage(char* s) override;
  ASIOError start() override;
  ASIOError stop() override;
  ASIOError getChannels(ASIOInt32* in, ASIOInt32* out) override;
  ASIOError getLatencies(ASIOInt32* in, ASIOInt32* out) override;
  ASIOError getBufferSize(ASIOInt32* mn, ASIOInt32* mx, ASIOInt32* pref, ASIOInt32* gran) override;
  ASIOError canSampleRate(ASIOSampleRate r) override;
  ASIOError getSampleRate(ASIOSampleRate* r) override;
  ASIOError setSampleRate(ASIOSampleRate r) override;
  ASIOError getClockSources(ASIOClockSource* c, ASIOInt32* n) override;
  ASIOError setClockSource(ASIOInt32 ref) override;
  ASIOError getSamplePosition(ASIOSamples* p, ASIOTimeStamp* t) override;
  ASIOError getChannelInfo(ASIOChannelInfo* i) override;
  ASIOError createBuffers(ASIOBufferInfo* b, ASIOInt32 n, ASIOInt32 size, ASIOCallbacks* cb) override;
  ASIOError disposeBuffers() override;
  ASIOError controlPanel() override;
  ASIOError future(ASIOInt32 sel, void* opt) override;
  ASIOError outputReady() override;

 private:
  ~Btd700Asio();
  ASIOError fail(ASIOError e, const std::string& msg);
  ASIOError openFailed(const OpenError& e, bool capture);
  Grid grid(uint32_t rate);
  int inputs(uint32_t rate);   // number of inputs offered at this rate
  int outputs();
  void disposeLocked();
  void applyDefaultRate();
  bool takeSnapshot();         // mode and period of the open streams; true if they changed
  void publishStream();        // for the control panel; needs ctl_
  void recoveryFailed();       // after a loss: have the worker ask again when the device is available
  bool onAudioThread() const { return core_->sh->onAudioThread(); }

  std::atomic<ULONG> refs_{1};
  std::shared_ptr<Core> core_;
  HANDLE worker_ = nullptr;
  HWND hwnd_ = nullptr;
  std::atomic<bool> init_{false};

  std::mutex ctl_;  // one life-cycle call at a time; getters never take it, so callbacks may use them
  std::shared_ptr<Engine> eng_;
  std::atomic<Engine*> live_{nullptr};  // eng_; only the audio thread may dereference it, because it keeps the engine alive
  std::atomic<uint32_t> rate_{48000}, pendingRate_{0};
  uint32_t defaultRate_ = 0;  // last SampleRate setting applied; guarded by ctl_
  // Snapshot of the open streams for the getters
  std::atomic<uint32_t> active_{0};  // bits 0 and 1: outputs, bit 2: microphone
  std::atomic<uint32_t> frames_{0}, period_{0};
  std::atomic<bool> hasIn_{false}, hasOut_{false}, shared_{false}, sharedIn_{false}, sharedOut_{false};
};
