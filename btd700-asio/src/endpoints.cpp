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

// Finding the BTD 700 endpoints, change notifications, and wording of device problems.
#include <windows.h>
#include <objbase.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <audioclient.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwctype>
#include <mutex>
#include <vector>
#include "backend.h"
#include "log.h"
#include "sizes.h"
#include "wasapi.h"

using Microsoft::WRL::ComPtr;

// Property of an endpoint that names the USB interface it belongs to.
static const PROPERTYKEY kInterfaceKey = {{0xb3f8fa53, 0x0004, 0x438e, {0x90, 0x03, 0x51, 0xa4, 0x6e, 0x13, 0x9b, 0xfc}}, 2};

WAVEFORMATEXTENSIBLE makeFormat(bool capture, uint32_t rate, SampleFmt f);

namespace {

struct Com {  // the host's thread may or may not have COM set up
  HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  ~Com() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

std::wstring str(IPropertyStore* p, const PROPERTYKEY& k) {
  PROPVARIANT v;
  PropVariantInit(&v);
  std::wstring s;
  if (SUCCEEDED(p->GetValue(k, &v)) && v.vt == VT_LPWSTR && v.pwszVal) s = v.pwszVal;
  PropVariantClear(&v);
  return s;
}

bool contains(std::wstring s, const wchar_t* what) {
  std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return (wchar_t)towupper(c); });
  return s.find(what) != std::wstring::npos;
}

struct Found { EndpointInfo e; GUID container{}; };

EpState mapState(DWORD st) {
  return st == DEVICE_STATE_ACTIVE ? EpState::Active : st == DEVICE_STATE_DISABLED ? EpState::Disabled : EpState::Unplugged;
}

std::vector<Found> list(IMMDeviceEnumerator* en, EDataFlow flow, const std::wstring& wantId) {
  std::vector<Found> r;
  ComPtr<IMMDeviceCollection> col;
  UINT n = 0;
  if (FAILED(en->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE | DEVICE_STATE_DISABLED | DEVICE_STATE_UNPLUGGED, &col)) || FAILED(col->GetCount(&n))) return r;
  for (UINT i = 0; i < n; i++) {
    ComPtr<IMMDevice> d;
    ComPtr<IPropertyStore> ps;
    LPWSTR id = nullptr;
    DWORD st = 0;
    if (FAILED(col->Item(i, &d)) || FAILED(d->GetId(&id))) continue;
    Found f;
    f.e.id = id;
    CoTaskMemFree(id);
    if (FAILED(d->GetState(&st)) || FAILED(d->OpenPropertyStore(STGM_READ, &ps))) continue;
    f.e.state = mapState(st);
    f.e.name = str(ps.Get(), PKEY_Device_FriendlyName);
    if (wantId.empty() ? !contains(str(ps.Get(), kInterfaceKey), L"VID_3542&PID_3001") && !contains(f.e.name, L"BTD 700")
                       : _wcsicmp(f.e.id.c_str(), wantId.c_str()) != 0)
      continue;
    PROPVARIANT v;
    PropVariantInit(&v);
    if (SUCCEEDED(ps->GetValue(PKEY_Device_ContainerId, &v)) && v.vt == VT_CLSID && v.puuid) f.container = *v.puuid;
    PropVariantClear(&v);
    r.push_back(std::move(f));
  }
  return r;
}

// Best state first; among equals the Windows default endpoint.
const Found* pick(IMMDeviceEnumerator* en, EDataFlow flow, const std::vector<Found>& v, const GUID* container) {
  std::wstring def;
  ComPtr<IMMDevice> d;
  LPWSTR id = nullptr;
  if (v.size() > 1 && SUCCEEDED(en->GetDefaultAudioEndpoint(flow, eConsole, &d)) && SUCCEEDED(d->GetId(&id))) {
    def = id;
    CoTaskMemFree(id);
  }
  const Found* best = nullptr;
  int bestScore = -1;
  for (const Found& f : v) {
    if (container && f.container != *container) continue;
    const int s = (f.e.state == EpState::Active ? 4 : f.e.state == EpState::Disabled ? 2 : 0) + (f.e.id == def);
    if (s > bestScore) { best = &f; bestScore = s; }
  }
  return best;
}

class Watcher final : public IMMNotificationClient {
 public:
  explicit Watcher(std::function<void(bool)> f) : f_(std::move(f)) {}
  STDMETHODIMP QueryInterface(REFIID r, void** p) override {
    if (r == __uuidof(IUnknown) || r == __uuidof(IMMNotificationClient)) { *p = this; AddRef(); return S_OK; }
    *p = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&n_); }
  STDMETHODIMP_(ULONG) Release() override {
    const LONG n = InterlockedDecrement(&n_);
    if (!n) delete this;
    return (ULONG)n;
  }
  STDMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) override { f_(false); return S_OK; }
  STDMETHODIMP OnDeviceAdded(LPCWSTR) override { f_(false); return S_OK; }
  STDMETHODIMP OnDeviceRemoved(LPCWSTR) override { f_(false); return S_OK; }
  STDMETHODIMP OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override { return S_OK; }
  STDMETHODIMP OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY k) override {
    // Property 3 of this set is "Allow applications to take exclusive control".
    const bool exclusive = IsEqualGUID(k.fmtid, kInterfaceKey.fmtid) && k.pid == 3;
    if (exclusive || IsEqualPropertyKey(k, PKEY_AudioEngine_DeviceFormat)) f_(true);
    return S_OK;
  }

 private:
  LONG n_ = 1;
  std::function<void(bool)> f_;
};

struct Watch {
  ComPtr<IMMDeviceEnumerator> en;
  ComPtr<Watcher> w;
  ~Watch() { if (en && w) en->UnregisterEndpointNotificationCallback(w.Get()); }
};

class WindowsPlatform final : public IPlatform {
 public:
  Devices discover(const Config& c) override {
    Com com;
    Devices r;
    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en)))) return r;
    const auto rs = list(en.Get(), eRender, c.renderId);
    const auto cs = list(en.Get(), eCapture, c.captureId);
    const Found* rf = pick(en.Get(), eRender, rs, nullptr);
    const Found* cf = pick(en.Get(), eCapture, cs, rf && c.captureId.empty() ? &rf->container : nullptr);
    if (rf) r.render = rf->e;
    if (cf) r.capture = cf->e;
    if (r.render.active()) {
      std::lock_guard g(m_);
      if (cachedId_ != r.render.id) {
        cached_ = Devices{};
        cachedId_ = probe(en.Get(), r.render.id, cached_) ? r.render.id : L"";
      }
      std::copy(std::begin(cached_.rateOk), std::end(cached_.rateOk), r.rateOk);
      r.minPeriod = cached_.minPeriod;
    }
    return r;
  }

  std::unique_ptr<IBackend> makeBackend(const Devices& d, const Config& c) override {
    return makeWasapiBackend(d.render.id, d.capture.id, c);
  }

  std::shared_ptr<void> watch(std::function<void(bool)> f) override {
    auto w = std::make_shared<Watch>();
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&w->en)))) return nullptr;
    w->w.Attach(new Watcher(std::move(f)));
    if (FAILED(w->en->RegisterEndpointNotificationCallback(w->w.Get()))) w->w.Reset();
    return w;
  }

 private:
  static bool probe(IMMDeviceEnumerator* en, const std::wstring& id, Devices& d) {
    ComPtr<IMMDevice> dev;
    ComPtr<IAudioClient> ac;
    if (FAILED(en->GetDevice(id.c_str(), &dev)) ||
        FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &ac)))
      return false;
    REFERENCE_TIME mn = 0;
    if (SUCCEEDED(ac->GetDevicePeriod(nullptr, &mn))) d.minPeriod = mn;
    for (int i = 0; i < 3; i++) {
      bool refused = true;
      for (SampleFmt f : {SampleFmt::Pcm24, SampleFmt::Pcm16}) {
        const auto w = makeFormat(false, kRates[i], f);
        // Only a clear "unsupported" counts; anything else (such as a busy device) says nothing about the format.
        if (ac->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, &w.Format, nullptr) != AUDCLNT_E_UNSUPPORTED_FORMAT) refused = false;
      }
      d.rateOk[i] = !refused;
    }
    return true;
  }
  std::mutex m_;
  std::wstring cachedId_;
  Devices cached_;
};
}  // namespace

std::shared_ptr<IPlatform> makeWindowsPlatform() { return std::make_shared<WindowsPlatform>(); }

std::string describeProblem(bool cap, EpState st, const OpenError& e) {  // at most 123 characters each
  const std::string what = cap ? "BTD 700 microphone" : "BTD 700 output";
  switch (st) {
    case EpState::None: return cap ? "BTD 700 microphone not found in Windows." : "BTD 700 not found. Plug in the dongle.";
    case EpState::Disabled: return what + " is disabled in Windows. Enable it in Settings > System > Sound > All sound devices.";
    case EpState::Unplugged: return what + " is not connected. Check the dongle and headphones.";
    case EpState::Active: break;
  }
  if (e.hr == AUDCLNT_E_DEVICE_IN_USE) return what + " is in use by another app that has exclusive control. Close that app or its audio.";
  if (e.hr == AUDCLNT_E_DEVICE_INVALIDATED) return what + " was disconnected or changed. Try again.";
  char b[124];
  if (e.exclusiveNotAllowed)
    snprintf(b, sizeof b, "%s: exclusive mode is switched off in Windows and shared mode failed (0x%08X).", what.c_str(), (unsigned)e.hr);
  else
    snprintf(b, sizeof b, "%s could not be opened (0x%08X).", what.c_str(), (unsigned)e.hr);
  return b;
}


