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

// State of one driver instance that the worker thread shares. The worker may outlive the COM object briefly.
#pragma once
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include "asio_sdk.h"
#include "backend.h"
#include "shared.h"
#include "status.h"

class Engine;

// Extra delay of the USB path beyond the device buffer, in samples. Only a value measured from the device
// clock belongs here (the log prints that measurement at every start); see DESIGN.md section 9.
inline constexpr uint32_t kUsbPipelineFrames = 0;

struct Core {
  explicit Core(std::shared_ptr<IPlatform> p) : plat(std::move(p)) {}

  std::shared_ptr<IPlatform> plat;
  std::shared_ptr<EngineShared> sh = std::make_shared<EngineShared>();

  // Short data lock. Never held while calling the host, the device or the audio thread.
  std::mutex st;
  Config cfg;
  Devices dev;
  std::wstring inUse;  // ID of the output while buffers exist
  std::string error;
  StreamStatus stream;           // fixed facts about the open buffers; the worker adds the live ones
  std::weak_ptr<Engine> engine;  // of those buffers
  std::atomic<bool> hasBuffers{false}, usesShared{false};  // recovery after a loss: sh->lossActive

  // Host callbacks for the worker.
  std::mutex cbM;
  std::condition_variable cbCv;
  ASIOCallbacks cb{};
  bool cbValid = false, inHostCall = false;
  std::atomic<bool> quit{false};

  Devices rediscover() {
    Config c;
    std::wstring id;
    { std::lock_guard g(st); c = cfg; id = inUse; }
    Devices d = plat->discover(c, id);
    std::lock_guard g(st);
    dev = d;
    return d;
  }
  void setError(const std::string& e) { std::lock_guard g(st); error = e; }
};

HANDLE startWorker(const std::shared_ptr<Core>& core);  // returns the thread handle
void stopWorker(Core& core, HANDLE thread);              // never waits for a host that is inside a callback
