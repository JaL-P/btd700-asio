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

// COM entry points and registration.
#include "driver.h"
#include "guids.h"
#include "log.h"
#include <olectl.h>
#include <string>

// Goes into the DLL's manifest (resource 2), which the control panel activates for its own windows.
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

static HMODULE g_module;
static std::atomic<long> g_locks{0};

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) g_module = h;
  return TRUE;
}

namespace {
class Factory final : public IClassFactory {  // static object, reference counts do not matter
 public:
  STDMETHODIMP QueryInterface(REFIID r, void** p) override {
    if (!p) return E_POINTER;
    if (r == IID_IUnknown || r == IID_IClassFactory) { *p = this; return S_OK; }
    *p = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return 2; }
  STDMETHODIMP_(ULONG) Release() override { return 1; }
  STDMETHODIMP CreateInstance(IUnknown* outer, REFIID r, void** p) override {
    if (!p) return E_POINTER;
    *p = nullptr;
    if (outer) return CLASS_E_NOAGGREGATION;
    try {
      auto* d = new Btd700Asio(makeWindowsPlatform());
      const HRESULT hr = d->QueryInterface(r, p);
      d->Release();
      return hr;
    } catch (const std::bad_alloc&) {
      return E_OUTOFMEMORY;
    }
  }
  STDMETHODIMP LockServer(BOOL lock) override { g_locks += lock ? 1 : -1; return S_OK; }
};
Factory g_factory;

LSTATUS setValue(HKEY root, const std::wstring& key, const wchar_t* name, const std::wstring& v) {
  HKEY k;
  LSTATUS e = RegCreateKeyExW(root, key.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr);
  if (e) return e;
  e = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
  RegCloseKey(k);
  return e;
}
const std::wstring kClsKey = std::wstring(L"SOFTWARE\\Classes\\CLSID\\") + kClsidText;
const std::wstring kAsioKey = std::wstring(L"SOFTWARE\\ASIO\\") + kDriverNameW;
}  // namespace

STDAPI DllGetClassObject(REFCLSID c, REFIID r, void** p) {
  if (!p) return E_POINTER;
  *p = nullptr;
  return c == CLSID_Btd700Asio ? g_factory.QueryInterface(r, p) : CLASS_E_CLASSNOTAVAILABLE;
}
STDAPI DllCanUnloadNow() { return g_objects == 0 && g_locks == 0 ? S_OK : S_FALSE; }

STDAPI DllUnregisterServer() {
  LSTATUS e = ERROR_SUCCESS;
  for (const std::wstring& k : {kAsioKey, kClsKey}) {
    const LSTATUS r = RegDeleteTreeW(HKEY_LOCAL_MACHINE, k.c_str());
    if (r && r != ERROR_FILE_NOT_FOUND) e = r;
  }
  return HRESULT_FROM_WIN32(e);
}
STDAPI DllRegisterServer() {
  wchar_t path[MAX_PATH * 4];
  const DWORD n = GetModuleFileNameW(g_module, path, ARRAYSIZE(path));
  if (!n || n >= ARRAYSIZE(path)) return SELFREG_E_CLASS;
  LSTATUS e = setValue(HKEY_LOCAL_MACHINE, kClsKey, nullptr, kDriverNameW);
  if (!e) e = setValue(HKEY_LOCAL_MACHINE, kClsKey + L"\\InprocServer32", nullptr, path);
  if (!e) e = setValue(HKEY_LOCAL_MACHINE, kClsKey + L"\\InprocServer32", L"ThreadingModel", L"Apartment");
  if (!e) e = setValue(HKEY_LOCAL_MACHINE, kAsioKey, L"CLSID", kClsidText);
  if (!e) e = setValue(HKEY_LOCAL_MACHINE, kAsioKey, L"Description", kDriverNameW);
  if (e) DllUnregisterServer();
  return HRESULT_FROM_WIN32(e);
}
