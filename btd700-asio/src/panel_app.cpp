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

// Standalone launcher for the BTD 700 ASIO control panel.
// Loads btd700_asio.dll beside this executable if present, otherwise uses the registered COM driver.
#include <windows.h>
#include <objbase.h>
#include <cstdio>
#include <string>
#include "asio_sdk.h"
#include "guids.h"

namespace {
std::wstring dllBesideExe() {
  wchar_t b[MAX_PATH * 4];
  const DWORD n = GetModuleFileNameW(nullptr, b, ARRAYSIZE(b));
  if (!n || n >= ARRAYSIZE(b)) return {};
  std::wstring s(b, n);
  const size_t sep = s.find_last_of(L"\\/");
  if (sep == std::wstring::npos) return {};
  return s.substr(0, sep + 1) + L"btd700_asio.dll";
}

IASIO* loadDriver(HMODULE& mod, HRESULT& hrOut) {
  mod = nullptr;
  hrOut = E_FAIL;
  void* p = nullptr;

  const std::wstring local = dllBesideExe();
  if (!local.empty() && GetFileAttributesW(local.c_str()) != INVALID_FILE_ATTRIBUTES) {
    mod = LoadLibraryW(local.c_str());
    if (!mod) {
      hrOut = HRESULT_FROM_WIN32(GetLastError());
      return nullptr;
    }
    using GetClassObj = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<GetClassObj>(reinterpret_cast<void*>(GetProcAddress(mod, "DllGetClassObject")));
    if (!get) {
      hrOut = HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
      FreeLibrary(mod);
      mod = nullptr;
      return nullptr;
    }
    IClassFactory* f = nullptr;
    hrOut = get(CLSID_Btd700Asio, IID_IClassFactory, reinterpret_cast<void**>(&f));
    if (SUCCEEDED(hrOut)) {
      hrOut = f->CreateInstance(nullptr, CLSID_Btd700Asio, &p);
      f->Release();
    }
    if (FAILED(hrOut)) {
      FreeLibrary(mod);
      mod = nullptr;
      return nullptr;
    }
  } else {
    hrOut = CoCreateInstance(CLSID_Btd700Asio, nullptr, CLSCTX_INPROC_SERVER, CLSID_Btd700Asio, &p);
  }
  return static_cast<IASIO*>(p);
}
}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
  const HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(initHr)) {
    MessageBoxW(nullptr, L"Could not initialize COM.", kDriverNameW, MB_ICONERROR);
    return 1;
  }

  HMODULE mod = nullptr;
  HRESULT hr = E_FAIL;
  IASIO* drv = loadDriver(mod, hr);
  if (!drv) {
    wchar_t msg[256];
    swprintf_s(msg,
               L"Could not load the BTD 700 ASIO driver (0x%08X).\n\n"
               L"Keep btd700_panel.exe next to btd700_asio.dll, or install the driver first.",
               static_cast<unsigned>(hr));
    MessageBoxW(nullptr, msg, kDriverNameW, MB_ICONERROR);
    CoUninitialize();
    return 1;
  }

  // Open the panel even if init() returns ASIOFalse (e.g., dongle unplugged or disabled)
  // so the user can see the diagnostic message and still change settings.
  drv->init(nullptr);
  drv->controlPanel();

  drv->Release();
  if (mod) {
    using CanUnload = HRESULT(WINAPI*)();
    auto canUnload = reinterpret_cast<CanUnload>(reinterpret_cast<void*>(GetProcAddress(mod, "DllCanUnloadNow")));
    if (!canUnload || canUnload() == S_OK) FreeLibrary(mod);
  }
  CoUninitialize();
  return 0;
}
