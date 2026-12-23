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

#include "config.h"
#include "log.h"
#include <windows.h>
#include <cwchar>

static const wchar_t kSec[] = L"driver";

std::wstring configPath() { return dataDir() + L"\\config.ini"; }

static std::wstring get(const std::wstring& f, const wchar_t* key) {
  wchar_t b[512] = L"";
  GetPrivateProfileStringW(kSec, key, L"", b, ARRAYSIZE(b), f.c_str());
  return b;
}

static int getInt(const std::wstring& f, const wchar_t* key, int def, int lo, int hi) {
  std::wstring s = get(f, key);
  if (s.empty()) return def;
  wchar_t* e = nullptr;
  long v = wcstol(s.c_str(), &e, 10);
  while (e && (*e == L' ' || *e == L'\t')) e++;
  if (!e || e == s.c_str() || *e || v < lo || v > hi) {
    logf(LogLevel::Error, "config: %s has the invalid value '%s', using %d", narrow(key).c_str(), narrow(s).c_str(), def);
    return def;
  }
  return (int)v;
}

Config loadConfig() {
  Config c;
  std::wstring f = configPath();
  c.dongle = get(f, L"Dongle");
  c.renderId = get(f, L"RenderId");
  c.captureId = get(f, L"CaptureId");
  c.enableMic = getInt(f, L"EnableMic", 0, 0, 1) != 0;
  c.preferredFrames = getInt(f, L"PreferredFrames", 0, 0, 2048);
  const int rate = getInt(f, L"SampleRate", 48000, 0, 1000000);
  if (rate == 44100 || rate == 48000 || rate == 96000) c.sampleRate = rate;
  else logf(LogLevel::Error, "config: SampleRate must be 44100, 48000 or 96000, using 48000");
  std::wstring b = get(f, L"OutputBits");
  if (b == L"16") c.outputBits = 16;
  else if (b == L"24") c.outputBits = 24;
  else if (!b.empty() && _wcsicmp(b.c_str(), L"auto") != 0)
    logf(LogLevel::Error, "config: OutputBits must be auto, 24 or 16, using auto");
  c.allowShared = getInt(f, L"AllowShared", 1, 0, 1) != 0;
  c.forceShared = getInt(f, L"ForceShared", 0, 0, 1) != 0;
  std::wstring l = get(f, L"LogLevel");
  if (_wcsicmp(l.c_str(), L"error") == 0) c.logLevel = 0;
  else if (_wcsicmp(l.c_str(), L"debug") == 0) c.logLevel = 2;
  setLogLevel((LogLevel)c.logLevel);
  return c;
}

void ensureConfigFile() {
  std::wstring f = configPath();
  CreateDirectoryW(dataDir().c_str(), nullptr);
  HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return;
  static const char text[] =
      "; BTD 700 ASIO settings. Changes make the driver ask the host for a restart.\r\n"
      "[driver]\r\n"
      "; 1 offers the headset microphone as an ASIO input (48 kHz only).\r\n"
      "; Opening it may switch the headphones to mono call quality.\r\n"
      "EnableMic=0\r\n"
      "; Sample rate a program finds when it opens the driver: 44100, 48000 or 96000. It can still choose another.\r\n"
      "SampleRate=48000\r\n"
      "; Default buffer size in samples. 0 = automatic (3 ms, the smallest the device accepts).\r\n"
      "; Whole milliseconds are steadiest: 144, 192, 240 or 480 at 48 kHz.\r\n"
      "PreferredFrames=0\r\n"
      "; auto, 24 or 16\r\n"
      "OutputBits=auto\r\n"
      "; 1 allows Windows shared mode (10 ms or more slower) if exclusive mode is not possible.\r\n"
      "AllowShared=1\r\n"
      "; 1 always uses shared mode, so other apps can play too. Adds about 10 ms.\r\n"
      "ForceShared=0\r\n"
      "; error, info or debug\r\n"
      "LogLevel=info\r\n"
      "; Only needed to choose between several dongles: Windows endpoint IDs.\r\n"
      ";RenderId=\r\n"
      ";CaptureId=\r\n"
      "; The dongle chosen in the control panel. Empty means automatic.\r\n"
      ";Dongle=\r\n";
  DWORD w;
  WriteFile(h, text, sizeof(text) - 1, &w, nullptr);
  CloseHandle(h);
}

bool saveConfigValue(const wchar_t* key, const std::wstring& value) {
  ensureConfigFile();
  return WritePrivateProfileStringW(kSec, key, value.c_str(), configPath().c_str()) != 0;
}
