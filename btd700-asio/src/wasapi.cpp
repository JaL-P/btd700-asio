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

// WASAPI streams: exclusive event-driven, then IAudioClient3 with a short period, then ordinary shared mode.
#include "wasapi.h"
#include <windows.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include "log.h"

using Microsoft::WRL::ComPtr;

WAVEFORMATEXTENSIBLE makeFormat(bool capture, uint32_t rate, SampleFmt f) {
  WAVEFORMATEXTENSIBLE w{};
  const WORD ch = capture ? 1 : 2, bits = (WORD)(8 * bytesPerSample(f));
  w.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
  w.Format.nChannels = ch;
  w.Format.nSamplesPerSec = rate;
  w.Format.wBitsPerSample = bits;
  w.Format.nBlockAlign = (WORD)(ch * bits / 8);
  w.Format.nAvgBytesPerSec = rate * w.Format.nBlockAlign;
  w.Format.cbSize = sizeof w - sizeof(WAVEFORMATEX);
  w.Samples.wValidBitsPerSample = bits;
  w.dwChannelMask = capture ? SPEAKER_FRONT_CENTER : SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
  w.SubFormat = f == SampleFmt::Float32 ? KSDATAFORMAT_SUBTYPE_IEEE_FLOAT : KSDATAFORMAT_SUBTYPE_PCM;
  return w;
}

namespace {

class Stream final : public IDeviceStream {
 public:
  ComPtr<IAudioClient> client;
  ComPtr<IAudioRenderClient> render;
  ComPtr<IAudioCaptureClient> capture;
  ComPtr<IAudioClock> clk;
  UINT64 clkFreq = 0;
  uint32_t rate = 48000;
  StreamInfo i;
  HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);

  ~Stream() override {
    render.Reset(); capture.Reset(); clk.Reset(); client.Reset();
    CloseHandle(ev);
  }
  HRESULT finish(bool cap) {
    HRESULT hr = client->SetEventHandle(ev);
    if (SUCCEEDED(hr)) hr = client->GetBufferSize(&i.bufferFrames);
    if (SUCCEEDED(hr)) hr = cap ? client->GetService(IID_PPV_ARGS(&capture)) : client->GetService(IID_PPV_ARGS(&render));
    if (SUCCEEDED(hr) && !cap && SUCCEEDED(client->GetService(IID_PPV_ARGS(&clk)))) clk->GetFrequency(&clkFreq);
    return hr;
  }

  const StreamInfo& info() const override { return i; }
  HANDLE event() const override { return ev; }
  HRESULT start() override { return client->Start(); }
  HRESULT stop() override { return client->Stop(); }
  HRESULT reset() override { return client->Reset(); }
  HRESULT getBuffer(uint32_t n, uint8_t** p) override { return render->GetBuffer(n, p); }
  HRESULT releaseBuffer(uint32_t n, bool silent) override {
    return render->ReleaseBuffer(n, silent ? AUDCLNT_BUFFERFLAGS_SILENT : 0);
  }
  HRESULT padding(uint32_t* n) override { return client->GetCurrentPadding(n); }
  HRESULT clock(double* f, int64_t* q) override {
    if (!clk || !clkFreq) return E_NOTIMPL;
    UINT64 p, t;
    const HRESULT hr = clk->GetPosition(&p, &t);
    if (hr != S_OK) return E_FAIL;
    *f = (double)p / (double)clkFreq * rate;
    *q = (int64_t)t;
    return S_OK;
  }
  HRESULT nextPacket(const int16_t** p, uint32_t* n, bool* silent) override {
    BYTE* b; UINT32 k; DWORD fl;
    const HRESULT hr = capture->GetBuffer(&b, &k, &fl, nullptr, nullptr);
    if (hr == AUDCLNT_S_BUFFER_EMPTY) return S_FALSE;
    if (FAILED(hr)) return hr;
    *p = (const int16_t*)b; *n = k; *silent = (fl & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
    return S_OK;
  }
  HRESULT releasePacket(uint32_t n) override { return capture->ReleaseBuffer(n); }
};

class Backend final : public IBackend {
 public:
  Backend(std::wstring r, std::wstring c, Config cfg) : id_{std::move(r), std::move(c)}, cfg_(std::move(cfg)) {}

  HRESULT open(bool cap, uint32_t rate, uint32_t frames, std::unique_ptr<IDeviceStream>& out, OpenError& err) override {
    ComPtr<IMMDeviceEnumerator> en;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en));
    ComPtr<IMMDevice> dev;
    if (SUCCEEDED(hr)) hr = en->GetDevice(id_[cap].c_str(), &dev);
    if (FAILED(hr)) return hr;

    std::unique_ptr<Stream> s;
    SampleFmt fmts[2] = {SampleFmt::Pcm24, SampleFmt::Pcm16};
    int nf = 2;
    if (cap) { fmts[0] = SampleFmt::Pcm16; nf = 1; }
    else if (rate == 96000 || cfg_.outputBits == 24) nf = 1;  // 96 kHz exists only with 24 bit
    else if (cfg_.outputBits == 16) { fmts[0] = SampleFmt::Pcm16; nf = 1; }
    if (cfg_.forceShared) hr = AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED;
    for (int f = 0; f < nf && !cfg_.forceShared; f++) {
      hr = exclusive(dev.Get(), cap, rate, frames, fmts[f], s);
      if (hr == AUDCLNT_E_DEVICE_IN_USE) {  // a stream that was just closed may need a moment
        Sleep(200);
        hr = exclusive(dev.Get(), cap, rate, frames, fmts[f], s);
      }
      if (hr != AUDCLNT_E_UNSUPPORTED_FORMAT) break;
    }
    if (FAILED(hr)) {
      if (!cfg_.forceShared) logf(LogLevel::Error, "%s: exclusive open failed (0x%08X)", cap ? "microphone" : "output", (unsigned)hr);
      if (hr == AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED) err.exclusiveNotAllowed = true;
      const bool gone = hr == AUDCLNT_E_DEVICE_INVALIDATED || hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
      if ((cfg_.allowShared || cfg_.forceShared) && !gone) {
        HRESULT h2 = shared(dev.Get(), cap, rate, frames, true, s);
        if (FAILED(h2)) h2 = shared(dev.Get(), cap, rate, frames, false, s);
        if (SUCCEEDED(h2)) hr = h2;
        else logf(LogLevel::Error, "shared open failed too (0x%08X)", (unsigned)h2);
      }
    }
    if (FAILED(hr)) return hr;
    s->rate = rate;
    logf(LogLevel::Info, "%s open: %s, %u Hz, %u bit, event every %u frames, device buffer %u frames",
         cap ? "microphone" : "output", s->i.shared ? "SHARED mode (slower)" : "exclusive mode", rate,
         8 * bytesPerSample(s->i.fmt), s->i.period, s->i.bufferFrames);
    out = std::move(s);
    return S_OK;
  }

 private:
  // A client whose Initialize failed must not be used again, so every attempt activates a new one.
  static HRESULT exclusive(IMMDevice* dev, bool cap, uint32_t rate, uint32_t frames, SampleFmt f, std::unique_ptr<Stream>& out) {
    const WAVEFORMATEXTENSIBLE w = makeFormat(cap, rate, f);
    REFERENCE_TIME dur = (REFERENCE_TIME)(1e7 * frames / rate + 0.5);
    for (int attempt = 0; attempt < 2; attempt++) {
      auto s = std::make_unique<Stream>();
      HRESULT hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &s->client);
      if (FAILED(hr)) return hr;
      hr = s->client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, dur, dur, &w.Format, nullptr);
      if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED && attempt == 0) {
        UINT32 n = 0;
        s->client->GetBufferSize(&n);
        logf(LogLevel::Info, "the device asked for %u frames instead of %u", n, frames);
        if (n != frames) return hr;  // the ASIO block must equal the device period
        continue;
      }
      if (FAILED(hr)) return hr;
      s->i.fmt = f;
      s->i.period = frames;
      hr = s->finish(cap);
      if (FAILED(hr)) return hr;
      if (s->i.bufferFrames != frames) {
        logf(LogLevel::Error, "the device buffer has %u frames instead of %u", s->i.bufferFrames, frames);
        return AUDCLNT_E_BUFFER_SIZE_ERROR;
      }
      out = std::move(s);
      return S_OK;
    }
    return E_FAIL;
  }

  static HRESULT shared(IMMDevice* dev, bool cap, uint32_t rate, uint32_t frames, bool low, std::unique_ptr<Stream>& out) {
    auto s = std::make_unique<Stream>();
    HRESULT hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &s->client);
    if (FAILED(hr)) return hr;
    s->i.shared = true;
    s->i.fmt = cap ? SampleFmt::Pcm16 : SampleFmt::Float32;
    if (low) {
      // Worth it only if Windows offers less than its usual period, and only in the mix format.
      ComPtr<IAudioClient3> c3;
      WAVEFORMATEX* mix = nullptr;
      if (cap || FAILED(s->client.As(&c3)) || FAILED(c3->GetMixFormat(&mix))) return E_NOTIMPL;
      UINT32 def = 0, fund = 0, mn = 0, mx = 0;
      hr = E_NOTIMPL;
      const auto* x = (const WAVEFORMATEXTENSIBLE*)mix;
      const bool usable = mix->nSamplesPerSec == rate && mix->nChannels == 2 && mix->wBitsPerSample == 32 &&
                          mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE && x->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
      if (usable && SUCCEEDED(c3->GetSharedModeEnginePeriod(mix, &def, &fund, &mn, &mx)) && mn < def) {
        hr = c3->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK, mn, mix, nullptr);
        s->i.period = mn;
      }
      CoTaskMemFree(mix);
      if (FAILED(hr)) return hr;
      hr = s->finish(cap);
      if (SUCCEEDED(hr) && s->i.bufferFrames < s->i.period + frames) hr = E_NOTIMPL;  // no room for one block
    } else {
      REFERENCE_TIME def = 100000;
      s->client->GetDevicePeriod(&def, nullptr);
      s->i.period = (uint32_t)(def * rate / 10000000);
      const WAVEFORMATEXTENSIBLE w = makeFormat(cap, rate, s->i.fmt);
      const REFERENCE_TIME dur = (REFERENCE_TIME)(1e7 * (2.0 * s->i.period + 2.0 * frames) / rate);
      hr = s->client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                 AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                     AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                 dur, 0, &w.Format, nullptr);
      if (SUCCEEDED(hr)) hr = s->finish(cap);
    }
    if (SUCCEEDED(hr)) out = std::move(s);
    return hr;
  }

  std::wstring id_[2];
  Config cfg_;
};
}  // namespace

std::unique_ptr<IBackend> makeWasapiBackend(std::wstring r, std::wstring c, Config cfg) {
  return std::make_unique<Backend>(std::move(r), std::move(c), std::move(cfg));
}


