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

#include "log.h"
#include <windows.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>

static std::atomic<int> g_level{(int)LogLevel::Info};

std::string narrow(const std::wstring& w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n, 0);
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
  return s;
}

std::wstring dataDir() {
  wchar_t b[MAX_PATH * 2];
  DWORD n = GetEnvironmentVariableW(L"BTD700ASIO_DATA_DIR", b, ARRAYSIZE(b));
  if (n > 0 && n < ARRAYSIZE(b)) return b;
  n = GetEnvironmentVariableW(L"LOCALAPPDATA", b, ARRAYSIZE(b));
  if (n == 0 || n >= ARRAYSIZE(b)) return {};
  return std::wstring(b) + L"\\BTD700ASIO";
}

std::wstring logPath() { return dataDir() + L"\\logs\\btd700asio.log"; }

void setLogLevel(LogLevel l) { g_level = (int)l; }

void logf(LogLevel l, const char* fmt, ...) {
  if ((int)l > g_level) return;
  char msg[1024];
  va_list a;
  va_start(a, fmt);
  _vsnprintf_s(msg, _TRUNCATE, fmt, a);
  va_end(a);
  SYSTEMTIME t;
  GetLocalTime(&t);
  char line[1200];
  int n = _snprintf_s(line, _TRUNCATE, "%04d-%02d-%02d %02d:%02d:%02d.%03d [%lu:%lu] %s%s\r\n", t.wYear, t.wMonth, t.wDay,
                      t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, GetCurrentProcessId(), GetCurrentThreadId(),
                      l == LogLevel::Error ? "ERROR " : "", msg);
  if (n < 0) n = (int)strlen(line);
  std::wstring d = dataDir();
  if (d.empty()) return;
  CreateDirectoryW(d.c_str(), nullptr);
  d += L"\\logs";
  CreateDirectoryW(d.c_str(), nullptr);
  std::wstring f = logPath();
  WIN32_FILE_ATTRIBUTE_DATA fa;
  if (GetFileAttributesExW(f.c_str(), GetFileExInfoStandard, &fa) && (fa.nFileSizeHigh || fa.nFileSizeLow > 1024 * 1024))
    MoveFileExW(f.c_str(), (f + L".1").c_str(), MOVEFILE_REPLACE_EXISTING);
  // Append access with full sharing: several hosts may log at once.
  HANDLE h = CreateFileW(f.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return;
  DWORD w;
  WriteFile(h, line, (DWORD)n, &w, nullptr);
  CloseHandle(h);
}


