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

// Live stream state, published by each driver instance so that a control panel in any process can show it.
#pragma once
#include <windows.h>
#include <cstdint>
#include <vector>

struct StreamStatus {
  uint32_t pid = 0;
  uint32_t running = 0, sharedOut = 0, sharedIn = 0;
  uint32_t rate = 0, frames = 0, period = 0;
  uint32_t hasOut = 0, outLatency = 0;  // samples, PC side only
  uint64_t late = 0, dropouts = 0;
  wchar_t program[64] = {};
};

// Owns one named read-only block while the program has ASIO buffers. Windows removes it if the program crashes.
// Used by one thread only.
class StatusPublisher {
 public:
  StatusPublisher() = default;
  StatusPublisher(const StatusPublisher&) = delete;
  StatusPublisher& operator=(const StatusPublisher&) = delete;
  ~StatusPublisher() { clear(); }
  void publish(StreamStatus s);
  void clear();

 private:
  HANDLE map_ = nullptr;
  void* view_ = nullptr;
  bool failed_ = false;
};

std::vector<StreamStatus> readStreams();
