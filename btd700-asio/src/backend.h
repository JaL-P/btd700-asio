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

// What the engine needs from the audio system. Implemented by WASAPI and by the simulator in test/unit.cpp.
#pragma once
#include <windows.h>
#include <audioclient.h>
#include <functional>
#include <memory>
#include <string>
#include "config.h"
#include "convert.h"

struct StreamInfo {
  bool shared = false;
  SampleFmt fmt = SampleFmt::Pcm24;
  uint32_t period = 0;        // frames between events
  uint32_t bufferFrames = 0;  // size of the device buffer
};

struct IDeviceStream {
  virtual ~IDeviceStream() = default;
  virtual const StreamInfo& info() const = 0;
  virtual HANDLE event() const = 0;
  virtual HRESULT start() = 0;
  virtual HRESULT stop() = 0;
  virtual HRESULT reset() = 0;
  // Render
  virtual HRESULT getBuffer(uint32_t frames, uint8_t** p) = 0;
  virtual HRESULT releaseBuffer(uint32_t frames, bool silent) = 0;
  virtual HRESULT padding(uint32_t* frames) = 0;
  virtual HRESULT clock(double* frames, int64_t* qpc100ns) = 0;
  // Capture: mono 16 bit. S_FALSE = nothing there.
  virtual HRESULT nextPacket(const int16_t** p, uint32_t* frames, bool* silent) = 0;
  virtual HRESULT releasePacket(uint32_t frames) = 0;
};

struct OpenError {
  HRESULT hr = S_OK;
  bool exclusiveNotAllowed = false;
};

struct IBackend {  // used on the audio thread only
  virtual ~IBackend() = default;
  virtual HRESULT open(bool capture, uint32_t rate, uint32_t frames, std::unique_ptr<IDeviceStream>& out, OpenError& err) = 0;
};

enum class EpState { None, Active, Disabled, Unplugged };
struct EndpointInfo {
  std::wstring id, name;
  EpState state = EpState::None;
  bool active() const { return state == EpState::Active; }
};
struct Devices {
  EndpointInfo render, capture;
  bool rateOk[3] = {true, true, true};  // same order as kRates
  int64_t minPeriod = 0;                // 100 ns units, 0 = unknown
};

struct IPlatform {
  virtual ~IPlatform() = default;
  virtual Devices discover(const Config& c) = 0;
  virtual std::unique_ptr<IBackend> makeBackend(const Devices& d, const Config& c) = 0;
  // Calls changed(formatOnly) from any thread until the returned object is destroyed.
  virtual std::shared_ptr<void> watch(std::function<void(bool)> changed) = 0;
};
std::shared_ptr<IPlatform> makeWindowsPlatform();

// User-readable reason why a direction cannot be used.
std::string describeProblem(bool capture, EpState st, const OpenError& e);


