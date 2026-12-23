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

#include "status.h"
#include <sddl.h>
#include <atomic>
#include <cstring>
#include <string>
#include "log.h"

namespace {
constexpr int kSlots = 16;
constexpr uint32_t kVersion = 1;

struct Block {
  uint32_t version;
  std::atomic<uint32_t> seq;  // odd while the data is being written
  StreamStatus data;
};

std::wstring slotName(int i) {
  // Tests use their own data folder; keep them out of the user's panel.
  const bool test = GetEnvironmentVariableW(L"BTD700ASIO_DATA_DIR", nullptr, 0) > 0;
  return std::wstring(L"Local\\BTD700ASIO.stream.") + (test ? L"test." : L"") + std::to_wstring(i);
}
}  // namespace

void StatusPublisher::publish(StreamStatus s) {
  if (failed_) return;
  if (!view_) {
    // Readable for the logged-on user even if the audio program runs as administrator.
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, FALSE};
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;OW)(A;;GA;;;SY)(A;;GR;;;IU)", SDDL_REVISION_1, &sa.lpSecurityDescriptor, nullptr))
      sa.lpSecurityDescriptor = nullptr;
    for (int i = 0; i < kSlots && !map_; i++) {
      map_ = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(Block), slotName(i).c_str());
      if (map_ && GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(map_); map_ = nullptr; }
    }
    if (sa.lpSecurityDescriptor) LocalFree(sa.lpSecurityDescriptor);
    view_ = map_ ? MapViewOfFile(map_, FILE_MAP_WRITE, 0, 0, sizeof(Block)) : nullptr;
    if (!view_) {
      const DWORD err = GetLastError();
      clear();
      failed_ = true;
      logf(LogLevel::Error, "the stream state cannot be shown in the control panel (error %lu)", err);
      return;
    }
  }
  s.pid = GetCurrentProcessId();
  wchar_t path[MAX_PATH] = {};
  if (const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH); n && n < MAX_PATH) {
    const wchar_t* name = wcsrchr(path, L'\\');
    wcsncpy_s(s.program, name ? name + 1 : path, _TRUNCATE);
  }
  Block& b = *(Block*)view_;
  b.seq.fetch_add(1);
  std::atomic_thread_fence(std::memory_order_release);
  memcpy(&b.data, &s, sizeof s);
  b.version = kVersion;
  b.seq.fetch_add(1, std::memory_order_release);
}

void StatusPublisher::clear() {
  if (view_) UnmapViewOfFile(view_);
  if (map_) CloseHandle(map_);
  view_ = nullptr;
  map_ = nullptr;
}

std::vector<StreamStatus> readStreams() {
  std::vector<StreamStatus> r;
  for (int i = 0; i < kSlots; i++) {
    const HANDLE m = OpenFileMappingW(FILE_MAP_READ, FALSE, slotName(i).c_str());
    if (!m) continue;
    if (const void* v = MapViewOfFile(m, FILE_MAP_READ, 0, 0, sizeof(Block))) {
      const Block& b = *(const Block*)v;
      for (int k = 0; k < 20; k++) {
        const uint32_t q = b.seq.load(std::memory_order_acquire);
        StreamStatus s;
        memcpy(&s, &b.data, sizeof s);
        const bool ok = b.version == kVersion;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (q && !(q & 1) && q == b.seq.load(std::memory_order_relaxed)) {
          s.program[ARRAYSIZE(s.program) - 1] = 0;
          if (ok && s.rate) r.push_back(s);
          break;
        }
        Sleep(0);
      }
      UnmapViewOfFile(v);
    }
    CloseHandle(m);
  }
  return r;
}
