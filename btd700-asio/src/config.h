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

// config.ini in dataDir(), section [driver].
#pragma once
#include <string>

struct Config {
  std::wstring dongle;               // USB instance ID of the chosen dongle, which holds its serial number; empty = automatic
  std::wstring renderId, captureId;  // manual overrides, stronger than dongle
  bool enableMic = false;   // off by default: a host that opens every input must not open the mic
  int sampleRate = 48000;   // the rate a host finds; it can still choose another
  int preferredFrames = 0;  // 0 = automatic
  int outputBits = 0;       // 0 = automatic
  bool allowShared = true;
  bool forceShared = false;  // never take the output exclusively; slower
  int logLevel = 1;
  bool operator==(const Config&) const = default;
};

std::wstring configPath();
Config loadConfig();
void ensureConfigFile();  // writes a commented default if there is none
bool saveConfigValue(const wchar_t* key, const std::wstring& value);
