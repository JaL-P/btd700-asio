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

#pragma once
#include <windows.h>
#include <string>
#include "backend.h"
#include "sizes.h"

struct PanelStatus {
  Config cfg;
  Devices dev;
  std::string error;
  uint32_t rate = 48000, frames = 0;
  bool shared = false, running = false;
  uint64_t glitches = 0, late = 0;
  int32_t inLatency = 0, outLatency = 0;
  Grid grid{};
};
void showPanel(HWND owner, const PanelStatus& s);


