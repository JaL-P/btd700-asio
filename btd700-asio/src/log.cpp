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

void setLogLevel(LogLevel l) { g_level = (int)l; }

namespace {
constexpr size_t kPath = MAX_PATH * 2 + 40;
struct LogPath {
  wchar_t file[kPath] = L"";
  LogPath() {
    const std::wstring d = dataDir();
    if (!d.empty()) _snwprintf_s(file, _TRUNCATE, L"%s\\logs\\btd700asio.log", d.c_str());
  }
};

// Looked up once. Has no destructor, so it stays valid while the DLL unloads.
const wchar_t* logPath() {
  static const LogPath p;
  return p.file;
}

void previousLog(wchar_t (&b)[kPath + 2]) { _snwprintf_s(b, _TRUNCATE, L"%s.1", logPath()); }

HANDLE openLog() {
  // Append access with full sharing: several hosts may log at once.
  return CreateFileW(logPath(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                     FILE_ATTRIBUTE_NORMAL, nullptr);
}

void createFolders() {
  wchar_t b[kPath];
  wcscpy_s(b, logPath());
  wchar_t* const file = wcsrchr(b, L'\\');
  *file = 0;
  wchar_t* const logs = wcsrchr(b, L'\\');
  *logs = 0;
  CreateDirectoryW(b, nullptr);
  *logs = L'\\';
  CreateDirectoryW(b, nullptr);
}

void rotate() {
  // One process at a time, and only if it is still needed: a second move would replace the full log with a new, almost empty one.
  const HANDLE m = CreateMutexW(nullptr, FALSE, L"Local\\BTD700ASIO.log");
  if (!m) return;
  const DWORD w = WaitForSingleObject(m, 0);
  if (w == WAIT_OBJECT_0 || w == WAIT_ABANDONED) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (GetFileAttributesExW(logPath(), GetFileExInfoStandard, &fa) && (fa.nFileSizeHigh || fa.nFileSizeLow >= kMaxLogBytes)) {
      wchar_t old[kPath + 2];
      previousLog(old);
      MoveFileExW(logPath(), old, MOVEFILE_REPLACE_EXISTING);
    }
    ReleaseMutex(m);
  }
  CloseHandle(m);
}

long long sizeOf(HANDLE h) {
  LARGE_INTEGER n;
  return GetFileSizeEx(h, &n) ? n.QuadPart : 0;
}
}  // namespace

void logf(LogLevel l, const char* fmt, ...) {
  if ((int)l > g_level || !*logPath()) return;
  SYSTEMTIME t;
  GetLocalTime(&t);
  char line[1200];
  constexpr int kText = sizeof line - 2;  // leaves room for the line end
  int n = _snprintf_s(line, kText, _TRUNCATE, "%04d-%02d-%02d %02d:%02d:%02d.%03d [%lu:%lu] %s", t.wYear, t.wMonth, t.wDay, t.wHour,
                      t.wMinute, t.wSecond, t.wMilliseconds, GetCurrentProcessId(), GetCurrentThreadId(), l == LogLevel::Error ? "ERROR " : "");
  if (n < 0) return;
  va_list a;
  va_start(a, fmt);
  const int m = _vsnprintf_s(line + n, kText - n, _TRUNCATE, fmt, a);
  va_end(a);
  n = m < 0 ? (int)strlen(line) : n + m;
  line[n++] = '\r';
  line[n++] = '\n';

  HANDLE h = openLog();
  if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PATH_NOT_FOUND) { createFolders(); h = openLog(); }
  if (h == INVALID_HANDLE_VALUE) return;
  if (sizeOf(h) >= kMaxLogBytes) {
    CloseHandle(h);
    rotate();
    h = openLog();
    if (h == INVALID_HANDLE_VALUE) return;
  }
  DWORD w;
  if (sizeOf(h) < 2 * kMaxLogBytes) WriteFile(h, line, (DWORD)n, &w, nullptr);  // a hard limit, in case the file cannot be moved
  CloseHandle(h);
}

void tidyLogs() {
  if (!*logPath()) return;
  wchar_t old[kPath + 2];
  previousLog(old);
  WIN32_FILE_ATTRIBUTE_DATA fa;
  if (!GetFileAttributesExW(old, GetFileExInfoStandard, &fa)) return;
  FILETIME now;
  GetSystemTimeAsFileTime(&now);
  const auto ticks = [](const FILETIME& f) { return (long long)((unsigned long long)f.dwHighDateTime << 32 | f.dwLowDateTime); };
  if (ticks(now) - ticks(fa.ftLastWriteTime) > 30LL * 24 * 3600 * 10'000'000) DeleteFileW(old);
}
