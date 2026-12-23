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

// File log (never called from the audio thread while it is running).
#pragma once
#include <string>

enum class LogLevel { Error = 0, Info = 1, Debug = 2 };

// %LOCALAPPDATA%\BTD700ASIO, or the BTD700ASIO_DATA_DIR environment variable
// (used by the tests so they never touch the user's settings).
std::wstring dataDir();
void setLogLevel(LogLevel l);
// Uses only the stack, and keeps no file open between lines.
void logf(LogLevel l, const char* fmt, ...);
// The log moves to btd700asio.log.1 at this size, replacing the previous one.
inline constexpr long long kMaxLogBytes = 512 * 1024;
// Deletes the previous log once it is 30 days old.
void tidyLogs();
std::string narrow(const std::wstring& w);
