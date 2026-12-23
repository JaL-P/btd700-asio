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

// Modal control panel with four tabs: Status, Settings, Info and About.
#include "panel.h"
#include <shellapi.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <thread>
#include "dongle.h"
#include "log.h"
#include "resource.h"
#include "status.h"

namespace {
const wchar_t* stateText(const EndpointInfo& e) {
  switch (e.state) {
    case EpState::Active: return L"active";
    case EpState::Disabled: return L"disabled in Windows";
    case EpState::Missing:
    case EpState::Unplugged: return L"not connected";
    default: return L"not found";
  }
}

enum Page { kStatus, kSettings, kInfo, kAbout, kPages };
constexpr const wchar_t* kTabNames[kPages] = {L"Status", L"Settings", L"Info", L"About"};

template <class... A> void setText(HWND page, int id, const wchar_t* fmt, A... a) {
  wchar_t b[600];
  _snwprintf_s(b, _TRUNCATE, fmt, a...);
  wchar_t old[600] = {};
  GetDlgItemTextW(page, id, old, 600);
  if (wcscmp(old, b) != 0) SetDlgItemTextW(page, id, b);  // no flicker from the timer
}

bool sameId(const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; }

std::wstring deviceText(const EndpointInfo& e) {
  if (!e.name.empty()) return e.name + L", " + stateText(e);
  std::wstring t = stateText(e);
  t[0] = (wchar_t)towupper(t[0]);
  return t;
}

void fillDevices(HWND h, const PanelStatus& s) {
  setText(h, IDC_ST_OUTPUT, L"%s", deviceText(s.dev.render).c_str());
  setText(h, IDC_ST_MIC, L"%s", s.cfg.enableMic ? deviceText(s.dev.capture).c_str() : L"Switched off");
  std::wstring rates;
  for (uint32_t r : {44100u, 48000u, 96000u})
    if (s.dev.rateOk[rateIndex(r)]) rates += (rates.empty() ? L"" : L", ") + std::to_wstring(r);
  setText(h, IDC_ST_RATES, L"%s", rates.empty() ? L"Not known while no dongle is available" : (rates + L" Hz").c_str());
}

HMODULE thisModule() {
  HMODULE mod = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&thisModule, &mod);
  return mod;
}

// The logo scaled to fit w x h, keeping its proportions. Null on failure; the caller owns the bitmap.
HBITMAP loadLogo(int w, int h) {
  using Microsoft::WRL::ComPtr;
  const HRSRC r = FindResourceW(thisModule(), MAKEINTRESOURCEW(IDR_ASIO_LOGO), RT_RCDATA);
  const HGLOBAL g = r ? LoadResource(thisModule(), r) : nullptr;
  if (!g || w <= 0 || h <= 0) return nullptr;
  ComPtr<IWICImagingFactory> f;
  ComPtr<IWICStream> st;
  ComPtr<IWICBitmapDecoder> dec;
  ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICFormatConverter> rgb;
  ComPtr<IWICBitmapScaler> scaled;
  UINT iw = 0, ih = 0;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) || FAILED(f->CreateStream(&st)) ||
      FAILED(st->InitializeFromMemory((BYTE*)LockResource(g), SizeofResource(thisModule(), r))) ||
      FAILED(f->CreateDecoderFromStream(st.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &dec)) || FAILED(dec->GetFrame(0, &frame)) ||
      FAILED(f->CreateFormatConverter(&rgb)) ||
      FAILED(rgb->Initialize(frame.Get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
      FAILED(rgb->GetSize(&iw, &ih)) || !iw || !ih)
    return nullptr;
  const double k = (std::min)((double)w / iw, (double)h / ih);
  const int sw = (std::max)(1, (int)(iw * k)), sh = (std::max)(1, (int)(ih * k));
  if (FAILED(f->CreateBitmapScaler(&scaled)) || FAILED(scaled->Initialize(rgb.Get(), sw, sh, WICBitmapInterpolationModeFant))) return nullptr;
  BITMAPINFO bi{};
  bi.bmiHeader = {sizeof(BITMAPINFOHEADER), sw, -sh, 1, 24, BI_RGB};
  void* bits = nullptr;
  const HBITMAP b = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  const UINT stride = (UINT)(sw * 3 + 3) & ~3u;
  if (b && FAILED(scaled->CopyPixels(nullptr, stride, stride * sh, (BYTE*)bits))) {
    DeleteObject(b);
    return nullptr;
  }
  return b;
}

void fillAbout(HWND h) {
  const HRSRC r = FindResourceW(thisModule(), MAKEINTRESOURCEW(VS_VERSION_INFO), RT_VERSION);
  const DWORD n = r ? SizeofResource(thisModule(), r) : 0;
  const HGLOBAL g = r ? LoadResource(thisModule(), r) : nullptr;
  if (!g) return;
  std::vector<BYTE> copy((const BYTE*)LockResource(g), (const BYTE*)LockResource(g) + n);
  copy.resize(n * 2 + 16);  // VerQueryValue may use room after the data
  VS_FIXEDFILEINFO* v = nullptr;
  UINT len = 0;
  if (VerQueryValueW(copy.data(), L"\\", (void**)&v, &len) && len >= sizeof *v)
    setText(h, IDC_VERSION, L"Version %u.%u.%u", HIWORD(v->dwFileVersionMS), LOWORD(v->dwFileVersionMS), HIWORD(v->dwFileVersionLS));
}

constexpr UINT kLinkRead = WM_APP + 1, kLinkSet = WM_APP + 2;
constexpr wchar_t kModeHint[] = L"Changes can interrupt the sound. The lists show what the dongle offers in the current mode. Broadcast is heard only by headphones that joined it.";

// The dongle can take seconds to answer, so it is only contacted from this one thread.
struct Panel {
  const PanelStatus& s;
  HANDLE cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  std::thread job;
  std::optional<LinkInfo> info;  // belongs to the job while busy
  std::wstring error;
  bool changed = false, busy = false;
  bool linkShown = false;  // the Status tab has the link of the dongle in use
  Config saved;
  HWND page[kPages] = {};
  HBITMAP logo = nullptr;
  HFONT bold = nullptr;
  bool streaming = false;  // decides both the text and the colour of the state
  int shown = 0;     // the dongle item the panel opened with
  WPARAM seq = 0;    // tells the current job's message from that of an abandoned one

  explicit Panel(const PanelStatus& st) : s(st), saved(st.cfg) {}
  Panel(const Panel&) = delete;
  Panel& operator=(const Panel&) = delete;
  ~Panel() {
    if (cancel) SetEvent(cancel);
    if (job.joinable()) job.join();
    if (cancel) CloseHandle(cancel);
    if (logo) DeleteObject(logo);
    if (bold) DeleteObject(bold);
  }
  void stop() {
    if (cancel) SetEvent(cancel);  // only a read can still be running here
    if (job.joinable()) job.join();
    seq++;
    busy = false;
  }
  bool start(HWND h, UINT done, std::function<void()> work) {
    stop();
    if (!cancel) return false;
    ResetEvent(cancel);
    error.clear();
    try {
      job = std::thread([h, done, n = seq, work = std::move(work)] { work(); PostMessageW(h, done, n, 0); });
    } catch (const std::exception&) { return false; }
    busy = true;
    return true;
  }
};

void checkMode(HWND h, LinkMode m) {
  CheckRadioButton(h, IDC_MODE_STANDARD, IDC_MODE_BROADCAST, IDC_MODE_STANDARD + (int)m);
}
std::optional<LinkMode> chosenMode(HWND h) {
  for (int id = IDC_MODE_STANDARD; id <= IDC_MODE_BROADCAST; id++)
    if (IsDlgButtonChecked(h, id) == BST_CHECKED) return (LinkMode)(id - IDC_MODE_STANDARD);
  return {};
}

LRESULT addItem(HWND c, const wchar_t* text, int data, bool select) {
  const LRESULT i = SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)text);
  SendMessageW(c, CB_SETITEMDATA, (WPARAM)i, data);
  if (select) SendMessageW(c, CB_SETCURSEL, (WPARAM)i, 0);
  return i;
}
int chosenItem(HWND h, int id, int none) {
  const LRESULT i = SendDlgItemMessageW(h, id, CB_GETCURSEL, 0, 0);
  return i < 0 ? none : (int)SendDlgItemMessageW(h, id, CB_GETITEMDATA, (WPARAM)i, 0);
}

// Transport and codec can be chosen in Standard and Gaming. The codec list is valid only for the current link.
void enableLink(HWND h, const Panel& p) {
  const bool on = !p.busy && p.info;
  const auto mode = chosenMode(h);
  const bool choice = on && mode && *mode != LinkMode::Broadcast;
  const auto filled = [h](int id) { return SendDlgItemMessageW(h, id, CB_GETCOUNT, 0, 0) > 0; };
  for (int id = IDC_MODE_STANDARD; id <= IDC_MODE_BROADCAST; id++) EnableWindow(GetDlgItem(h, id), on);
  EnableWindow(GetDlgItem(h, IDC_TRANSPORT), choice && filled(IDC_TRANSPORT));
  EnableWindow(GetDlgItem(h, IDC_CODEC), choice && filled(IDC_CODEC) && p.info->link.mode == *mode &&
                                             chosenItem(h, IDC_TRANSPORT, p.info->link.transport) == p.info->link.transport);
}

constexpr int kAutomatic = -1, kFromConfig = -2, kMissing = -3;  // other items are indexes into Devices::outputs

// Nothing if RenderId names an output that is not there: its dongle is unknown, and no other may take its place.
std::optional<std::wstring> chosenDongle(HWND h, const Panel& p) {
  const Devices& d = p.s.dev;
  const int i = chosenItem(h, IDC_DONGLE, p.shown);
  if (i == kFromConfig && d.render.id.empty()) return {};
  return i >= 0 ? d.outputs[i].dongle : i == kAutomatic ? d.automatic : i == kMissing ? p.s.cfg.dongle : d.render.dongle;
}

// The Status tab describes the dongle in use, not one that is only being looked at in the list.
bool inUseChosen(HWND h, const Panel& p) { return sameId(chosenDongle(h, p).value_or(L""), p.s.dev.render.dongle); }

void showLinkStatus(HWND h, Panel& p) {
  if (!inUseChosen(h, p)) return;
  p.linkShown = true;
  if (!p.info) { setText(p.page[kStatus], IDC_ST_LINK, L"Not available"); return; }
  constexpr const wchar_t* modes[] = {L"Standard", L"Gaming", L"Broadcast"};
  std::wstring t = modes[(int)p.info->link.mode];
  for (int b = 0; b < (int)std::size(kCodecNames); b++) if (p.info->codec == (1 << b)) t += std::wstring(L", ") + kCodecNames[b];
  wchar_t q[40] = L"";
  if (p.info->quality) swprintf_s(q, L", %d-bit, %g kHz", p.info->quality->bits, p.info->quality->hz / 1000.0);
  setText(p.page[kStatus], IDC_ST_LINK, L"%s%s", t.c_str(), q);
}

void fillLink(HWND h, Panel& p) {
  if (p.info) {
    const LinkInfo& i = *p.info;
    checkMode(h, i.link.mode);
    const HWND t = GetDlgItem(h, IDC_TRANSPORT), c = GetDlgItem(h, IDC_CODEC);
    SendMessageW(t, CB_RESETCONTENT, 0, 0);
    if (i.transports == 3 || i.link.transport == 3)
      addItem(t, i.link.connected == 1 ? L"Automatic (now Bluetooth Classic)" : i.link.connected == 2 ? L"Automatic (now LE Audio)" : L"Automatic",
              3, i.link.transport == 3);
    if ((i.transports & 1) || i.link.transport == 1) addItem(t, L"Bluetooth Classic", 1, i.link.transport == 1);
    if ((i.transports & 2) || i.link.transport == 2) addItem(t, L"LE Audio", 2, i.link.transport == 2);
    SendMessageW(c, CB_RESETCONTENT, 0, 0);
    for (int b = 0; b < (int)std::size(kCodecNames); b++)
      if ((i.codecs | i.codec) & (1 << b)) addItem(c, kCodecNames[b], 1 << b, i.codec == (1 << b));
    wchar_t q[60] = L"not reported";
    if (i.quality) swprintf_s(q, L"%d-bit, %g kHz (reported by the dongle)", i.quality->bits, i.quality->hz / 1000.0);
    SetDlgItemTextW(h, IDC_QUALITY, q);
  }
  showLinkStatus(h, p);
  enableLink(h, p);
}

void fillDongles(HWND h, Panel& p) {
  const PanelStatus& s = p.s;
  const HWND c = GetDlgItem(h, IDC_DONGLE);
  const auto label = [](const EndpointInfo& e) { return e.active() ? e.name : e.name + L", " + stateText(e); };
  p.shown = !s.cfg.renderId.empty() ? kFromConfig : s.cfg.dongle.empty() ? kAutomatic : kMissing;
  std::wstring now;
  for (int i = 0; i < (int)s.dev.outputs.size(); i++) {
    const EndpointInfo& e = s.dev.outputs[i];
    if (sameId(e.dongle, s.dev.automatic)) now = L": " + e.name;
    if (p.shown == kMissing && sameId(e.dongle, s.cfg.dongle)) p.shown = i;
  }
  addItem(c, (L"Automatic" + now).c_str(), kAutomatic, p.shown == kAutomatic);
  for (int i = 0; i < (int)s.dev.outputs.size(); i++) addItem(c, label(s.dev.outputs[i]).c_str(), i, p.shown == i);
  if (p.shown == kFromConfig) addItem(c, L"Set by RenderId in the config file", kFromConfig, true);
  if (p.shown == kMissing) addItem(c, L"Chosen dongle, not connected", kMissing, true);
}

// Shows the Bluetooth link of the dongle selected in the list.
void readLink(HWND h, Panel& p) {
  for (int id = IDC_MODE_STANDARD; id <= IDC_MODE_BROADCAST; id++) CheckDlgButton(h, id, BST_UNCHECKED);
  for (int id : {IDC_TRANSPORT, IDC_CODEC}) SendDlgItemMessageW(h, id, CB_RESETCONTENT, 0, 0);
  SetDlgItemTextW(h, IDC_QUALITY, L"");
  p.stop();
  const auto dongle = chosenDongle(h, p);
  const bool ok = dongle && p.start(h, kLinkRead, [&p, d = *dongle] { p.info = readLinkInfo(d, p.cancel, p.error); });
  if (!ok) p.info.reset();
  SetDlgItemTextW(h, IDC_MODE_NOTE, ok ? L"Reading from the dongle..." : dongle ? L"The dongle could not be read." : L"The output that RenderId names was not found, so its dongle is unknown.");
  if (!p.linkShown) SetDlgItemTextW(p.page[kStatus], IDC_ST_LINK, !ok ? L"Not available" : inUseChosen(h, p) ? L"Reading from the dongle..." : L"Not read");
  enableLink(h, p);
}

void focusOn(HWND main, int id) { SendMessageW(main, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(main, id), TRUE); }

// While the link is being changed, nothing else on the Settings tab can be edited: it is already saved.
void enableSettings(HWND h, bool on) {
  const HWND main = GetParent(h);
  if (!on) focusOn(main, IDCANCEL);  // a disabled control would keep the keyboard from the dialog
  for (int id : {IDC_DONGLE, IDC_RATE, IDC_FRAMES, IDC_MIC}) EnableWindow(GetDlgItem(h, id), on);
  EnableWindow(GetDlgItem(main, IDOK), on);
  if (on && GetFocus() == GetDlgItem(main, IDCANCEL)) focusOn(main, IDOK);
}

void selectPage(HWND main, const Panel& p, int n) {
  for (int i = 0; i < kPages; i++)
    if (i != n && IsChild(p.page[i], GetFocus())) focusOn(main, IDC_TAB);  // a hidden control must not get keys
  SendDlgItemMessageW(main, IDC_TAB, TCM_SETCURSEL, (WPARAM)n, 0);
  for (int i = 0; i < kPages; i++) ShowWindow(p.page[i], i == n ? SW_SHOW : SW_HIDE);
}

void initSettings(HWND h, Panel& p) {
  const PanelStatus& s = p.s;
  CheckDlgButton(h, IDC_MIC, s.cfg.enableMic ? BST_CHECKED : BST_UNCHECKED);
  const HWND rates = GetDlgItem(h, IDC_RATE);
  for (const auto& [hz, text] : {std::pair{44100, L"44100 Hz"}, {48000, L"48000 Hz"}, {96000, L"96000 Hz (playback only, no microphone)"}}) {
    const LRESULT i = SendMessageW(rates, CB_ADDSTRING, 0, (LPARAM)text);
    SendMessageW(rates, CB_SETITEMDATA, (WPARAM)i, hz);
    if (hz == s.cfg.sampleRate) SendMessageW(rates, CB_SETCURSEL, (WPARAM)i, 0);
  }
  const HWND c = GetDlgItem(h, IDC_FRAMES);
  auto add = [&](int frames, const wchar_t* text) {
    const LRESULT i = SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)text);
    SendMessageW(c, CB_SETITEMDATA, (WPARAM)i, frames);
    if (frames == s.cfg.preferredFrames) SendMessageW(c, CB_SETCURSEL, (WPARAM)i, 0);
  };
  wchar_t t[80];
  swprintf_s(t, L"Automatic (%d samples, lowest delay)", gridFor(s.rate, s.dev.minPeriod, 0).preferred);
  add(0, t);
  bool listed = s.cfg.preferredFrames == 0;
  for (int f : {144, 192, 240, 256, 288, 384, 480, 512, 960, 1024, 2048}) {
    if (f < s.grid.min) continue;
    swprintf_s(t, L"%d samples (%.1f ms)", f, 1000.0 * f / s.rate);
    add(f, t);
    listed |= f == s.cfg.preferredFrames;
  }
  if (!listed) { swprintf_s(t, L"%d samples (from the config file)", s.cfg.preferredFrames); add(s.cfg.preferredFrames, t); }
  fillDongles(h, p);
  readLink(h, p);
}

// Saves the Settings tab. Returns false while the panel has to stay open.
bool applySettings(HWND h, Panel& p) {
  Config& c = p.saved;
  const bool mic = IsDlgButtonChecked(h, IDC_MIC) == BST_CHECKED;
  const int f = chosenItem(h, IDC_FRAMES, c.preferredFrames), rate = chosenItem(h, IDC_RATE, c.sampleRate);
  bool ok = true;
  const int item = chosenItem(h, IDC_DONGLE, p.shown);
  const std::wstring dongle = chosenDongle(h, p).value_or(L"");
  if (item != p.shown) {  // a choice here replaces the manual overrides
    if (!c.renderId.empty()) ok &= saveConfigValue(L"RenderId", L"");
    if (!c.captureId.empty()) ok &= saveConfigValue(L"CaptureId", L"");
    ok &= saveConfigValue(L"Dongle", item == kAutomatic ? L"" : dongle);
    if (ok) p.shown = item;
  }
  if (rate != c.sampleRate && (ok &= saveConfigValue(L"SampleRate", std::to_wstring(rate)))) c.sampleRate = rate;
  if (mic != c.enableMic && (ok &= saveConfigValue(L"EnableMic", mic ? L"1" : L"0"))) c.enableMic = mic;
  if (f != c.preferredFrames && (ok &= saveConfigValue(L"PreferredFrames", std::to_wstring(f)))) c.preferredFrames = f;
  if (!ok) { MessageBoxW(h, L"The settings could not be saved.", L"BTD 700 ASIO", MB_ICONERROR); return false; }
  if (!p.busy && p.info) {
    const LinkState now = p.info->link;
    LinkState want = now;
    want.mode = chosenMode(h).value_or(now.mode);
    if (IsWindowEnabled(GetDlgItem(h, IDC_TRANSPORT))) want.transport = (uint8_t)chosenItem(h, IDC_TRANSPORT, now.transport);
    const uint8_t codec = IsWindowEnabled(GetDlgItem(h, IDC_CODEC)) ? (uint8_t)chosenItem(h, IDC_CODEC, p.info->codec) : p.info->codec;
    const bool link = want.mode != now.mode || want.transport != now.transport;
    if (link || codec != p.info->codec) {
      if (p.start(h, kLinkSet, [&p, dongle, link, want, codec] {
            p.changed = link ? setLink(dongle, want, p.cancel, p.error) : setCodec(dongle, codec, p.cancel, p.error);
            std::wstring ignored;
            if (!p.changed) if (auto i = readLinkInfo(dongle, p.cancel, ignored)) p.info = i;
          })) {
        enableSettings(h, false);
        enableLink(h, p);
        SetDlgItemTextW(h, IDC_MODE_NOTE, L"Changing the Bluetooth link...");
        selectPage(GetParent(h), p, kSettings);  // progress and errors appear there
        return false;
      }
      MessageBoxW(h, L"The Bluetooth link could not be changed.", L"BTD 700 ASIO", MB_ICONERROR);
    }
  }
  return true;
}

constexpr UINT_PTR kStreamTimer = 1;

// Shows what the driver is doing now, in this program or another one. A playing stream comes first, then our own.
void showStream(Panel& p) {
  const HWND h = p.page[kStatus];
  const auto streams = readStreams();
  const auto rank = [](const StreamStatus& s) { return (s.running ? 2 : 0) + (s.pid == GetCurrentProcessId()); };
  const auto it = std::max_element(streams.begin(), streams.end(), [&](const auto& a, const auto& b) { return rank(a) < rank(b); });
  const StreamStatus* s = it == streams.end() ? nullptr : &*it;

  wchar_t state[160] = L"Not active";
  if (s && !s->running) _snwprintf_s(state, _TRUNCATE, L"Not active, ready in %s", s->program);
  if (s && s->running)
    _snwprintf_s(state, _TRUNCATE, L"Active in %s, %s", s->program,
                 s->sharedOut && s->sharedIn ? L"shared mode" : s->sharedOut ? L"output in shared mode"
                 : s->sharedIn ? L"mic in shared mode" : L"exclusive mode");
  wchar_t old[160] = {};
  GetDlgItemTextW(h, IDC_ST_STATE, old, 160);
  const bool now = s && s->running;
  if (now != p.streaming || wcscmp(old, state) != 0) {
    p.streaming = now;
    SetDlgItemTextW(h, IDC_ST_STATE, state);
    // This control has no background of its own, so the page has to clear the old text.
    RECT r;
    GetWindowRect(GetDlgItem(h, IDC_ST_STATE), &r);
    MapWindowPoints(nullptr, h, (POINT*)&r, 2);
    RedrawWindow(h, &r, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
  }

  const uint32_t rate = s ? s->rate : p.s.rate, frames = s ? s->frames : (uint32_t)p.s.grid.preferred;
  const wchar_t* def = s ? L"" : L", default";
  setText(h, IDC_ST_RATE, L"%u Hz%s", rate, def);
  setText(h, IDC_ST_BUFFER, L"%u samples (%.1f ms)%s", frames, frames * 1000.0 / rate, def);
  const Grid g = gridFor(rate, p.s.dev.minPeriod, 0);
  setText(h, IDC_ST_BUFFERS, L"%d to %d samples in steps of %d, at %u Hz", g.min, g.max, g.step, rate);
  if (s && s->hasOut) setText(h, IDC_ST_DELAY, L"%.1f ms, Bluetooth not included", s->outLatency * 1000.0 / rate);
  else setText(h, IDC_ST_DELAY, L"%s", s ? L"No output in use" : L"Shown while a program uses the driver");
  setText(h, IDC_ST_LATE, L"%llu", s ? s->late : 0ull);
  setText(h, IDC_ST_DROPOUTS, L"%llu", s ? s->dropouts : 0ull);
  if (s && (s->sharedOut || s->sharedIn) && !p.s.cfg.forceShared)
    setText(h, IDC_ST_NOTE, L"Exclusive mode was refused, so the delay is higher. Check 'Allow applications to take exclusive control' for the %s in Windows.",
            s->sharedOut && s->sharedIn ? L"output and microphone" : s->sharedOut ? L"output" : L"microphone");
  else setText(h, IDC_ST_NOTE, L"%s", std::wstring(p.s.error.begin(), p.s.error.end()).c_str());
}

void openFolder(HWND h, const std::wstring& path) {
  if ((INT_PTR)ShellExecuteW(h, L"explore", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL) <= 32)
    MessageBoxW(h, (L"The folder could not be opened:\n" + path).c_str(), L"BTD 700 ASIO", MB_ICONERROR);
}

// One procedure for all pages: control IDs are unique across them.
INT_PTR CALLBACK pageProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_INITDIALOG) {
    SetWindowLongPtrW(h, GWLP_USERDATA, l);
    EnableThemeDialogTexture(h, ETDT_ENABLETAB);
    return FALSE;
  }
  Panel* const pp = (Panel*)GetWindowLongPtrW(h, GWLP_USERDATA);
  if (!pp) return FALSE;
  Panel& p = *pp;
  switch (m) {
    case WM_NOTIFY: {
      const NMHDR& n = *(const NMHDR*)l;
      if (n.idFrom < IDC_LINK_SOURCE || n.idFrom > IDC_LINK_STEINBERG || (n.code != NM_CLICK && n.code != NM_RETURN)) return FALSE;
      const wchar_t* url = ((const NMLINK*)l)->item.szUrl;
      if ((INT_PTR)ShellExecuteW(h, L"open", url, nullptr, nullptr, SW_SHOWNORMAL) <= 32)
        MessageBoxW(h, (std::wstring(L"The link could not be opened:\n") + url).c_str(), L"BTD 700 ASIO", MB_ICONERROR);
      return TRUE;
    }
    case WM_CTLCOLORSTATIC: {
      const int id = GetDlgCtrlID((HWND)l);
      if (id != IDC_ST_STATE && id != IDC_ST_OUTPUT && id != IDC_ST_MIC) return FALSE;
      HIGHCONTRASTW hc{sizeof hc};
      if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON)) return FALSE;
      const bool active = id == IDC_ST_STATE ? p.streaming : id == IDC_ST_OUTPUT ? p.s.dev.render.active() : p.s.cfg.enableMic && p.s.dev.capture.active();
      SetTextColor((HDC)w, active ? RGB(0, 100, 0) : RGB(192, 0, 0));
      SetBkMode((HDC)w, TRANSPARENT);
      return (INT_PTR)GetStockObject(NULL_BRUSH);  // the page paints the background, see showStream
    }
    case kLinkRead:
    case kLinkSet:
      if (w != p.seq) return TRUE;
      p.busy = false;
      if (m == kLinkSet && p.changed) { EndDialog(GetParent(h), IDOK); return TRUE; }
      fillLink(h, p);
      if (m == kLinkSet) enableSettings(h, true);
      SetDlgItemTextW(h, IDC_MODE_NOTE, p.error.empty() ? kModeHint : p.error.c_str());
      return TRUE;
    case WM_COMMAND: {
      const int id = LOWORD(w);
      if ((id >= IDC_MODE_STANDARD && id <= IDC_MODE_BROADCAST) || (id == IDC_TRANSPORT && HIWORD(w) == CBN_SELCHANGE)) {
        enableLink(h, p);
      } else if (id == IDC_DONGLE && HIWORD(w) == CBN_SELCHANGE) {
        readLink(h, p);
      } else if (id == IDC_OPENCFG) {
        ensureConfigFile();
        openFolder(h, dataDir());
      } else if (id == IDC_OPENLOG) {
        ensureConfigFile();  // creates the parent folder
        const std::wstring logs = dataDir() + L"\\logs";
        CreateDirectoryW(logs.c_str(), nullptr);
        openFolder(h, logs);
      }
      return TRUE;
    }
  }
  return FALSE;
}

// Status values and links stand out from their labels.
void makeBold(Panel& p) {
  LOGFONTW f{};
  if (!GetObjectW((HFONT)SendMessageW(p.page[kStatus], WM_GETFONT, 0, 0), sizeof f, &f)) return;
  f.lfWeight = FW_BOLD;
  p.bold = CreateFontIndirectW(&f);
  if (!p.bold) return;
  constexpr int ids[] = {IDC_ST_STATE, IDC_ST_RATE, IDC_ST_BUFFER, IDC_ST_DELAY, IDC_ST_OUTPUT, IDC_ST_MIC, IDC_ST_LINK, IDC_ST_LATE, IDC_ST_DROPOUTS,
                         IDC_QUALITY, IDC_ST_RATES, IDC_ST_BUFFERS, IDC_VERSION,
                         IDC_LINK_SOURCE, IDC_LINK_CONTROLS, IDC_LINK_CHECKED, IDC_LINK_SENNHEISER, IDC_LINK_STEINBERG};
  for (const HWND page : p.page)
    for (const int id : ids)
      if (const HWND c = GetDlgItem(page, id)) SendMessageW(c, WM_SETFONT, (WPARAM)p.bold, FALSE);
}

INT_PTR CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_INITDIALOG: {
      Panel& p = *(Panel*)l;
      SetWindowLongPtrW(h, GWLP_USERDATA, l);
      const HWND tab = GetDlgItem(h, IDC_TAB);
      for (int i = 0; i < kPages; i++) {
        TCITEMW t{};
        t.mask = TCIF_TEXT;
        t.pszText = const_cast<wchar_t*>(kTabNames[i]);
        SendMessageW(tab, TCM_INSERTITEMW, (WPARAM)i, (LPARAM)&t);
      }
      RECT r;
      GetWindowRect(tab, &r);
      MapWindowPoints(nullptr, h, (POINT*)&r, 2);
      SendMessageW(tab, TCM_ADJUSTRECT, FALSE, (LPARAM)&r);
      for (int i = 0; i < kPages; i++) {
        p.page[i] = CreateDialogParamW(thisModule(), MAKEINTRESOURCEW(IDD_PAGE_STATUS + i), h, pageProc, l);
        if (!p.page[i]) {
          logf(LogLevel::Error, "control panel page %d could not be created (error %lu)", i, GetLastError());
          EndDialog(h, IDCANCEL);
          return TRUE;
        }
        SetWindowPos(p.page[i], HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE);
      }
      makeBold(p);
      fillDevices(p.page[kStatus], p.s);
      showStream(p);
      SetTimer(h, kStreamTimer, 500, nullptr);
      fillAbout(p.page[kAbout]);
      const HWND logo = GetDlgItem(p.page[kAbout], IDC_LOGO);
      RECT lr{};
      GetClientRect(logo, &lr);
      p.logo = loadLogo(lr.right, lr.bottom);
      if (p.logo) SendMessageW(logo, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)p.logo);
      else logf(LogLevel::Error, "the ASIO logo could not be loaded");
      initSettings(p.page[kSettings], p);
      selectPage(h, p, kStatus);
      SetFocus(tab);
      return FALSE;
    }
    case WM_TIMER:
      if (w == kStreamTimer) showStream(*(Panel*)GetWindowLongPtrW(h, GWLP_USERDATA));
      return TRUE;
    case WM_NOTIFY: {
      const NMHDR& n = *(const NMHDR*)l;
      if (n.idFrom == IDC_TAB && n.code == TCN_SELCHANGE)
        selectPage(h, *(Panel*)GetWindowLongPtrW(h, GWLP_USERDATA), (int)SendMessageW(n.hwndFrom, TCM_GETCURSEL, 0, 0));
      return FALSE;
    }
    case WM_COMMAND:
      if (LOWORD(w) == IDOK) {
        Panel& p = *(Panel*)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (applySettings(p.page[kSettings], p)) EndDialog(h, IDOK);
      } else if (LOWORD(w) == IDCANCEL) {
        EndDialog(h, IDCANCEL);
      } else if (const auto* p = (const Panel*)GetWindowLongPtrW(h, GWLP_USERDATA)) {
        // Enter on a button in a page is reported here, not to the page.
        for (const HWND page : p->page)
          if (const HWND b = page ? GetDlgItem(page, LOWORD(w)) : nullptr) SendMessageW(page, WM_COMMAND, w, (LPARAM)b);
      }
      return TRUE;
  }
  return FALSE;
}

// The host decides which common controls a program gets; this selects the current ones for our windows only.
struct ModernControls {
  HANDLE ctx = INVALID_HANDLE_VALUE;
  ULONG_PTR cookie = 0;
  bool on = false;
  ModernControls() {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(thisModule(), path, MAX_PATH);
    if (!n || n == MAX_PATH) return;
    ACTCTXW a{};
    a.cbSize = sizeof a;
    a.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
    a.lpSource = path;
    a.hModule = thisModule();
    a.lpResourceName = MAKEINTRESOURCEW(2);  // the DLL's manifest
    ctx = CreateActCtxW(&a);
    on = ctx != INVALID_HANDLE_VALUE && ActivateActCtx(ctx, &cookie);
  }
  ~ModernControls() {
    if (on) DeactivateActCtx(0, cookie);
    if (ctx != INVALID_HANDLE_VALUE) ReleaseActCtx(ctx);
  }
  ModernControls(const ModernControls&) = delete;
  ModernControls& operator=(const ModernControls&) = delete;
};
}  // namespace

void showPanel(HWND owner, const PanelStatus& s) {
  const ModernControls modern;
  const INITCOMMONCONTROLSEX icc{sizeof icc, ICC_TAB_CLASSES | ICC_STANDARD_CLASSES | ICC_LINK_CLASS};
  InitCommonControlsEx(&icc);
  Panel p(s);  // its destructor ends the dongle thread before we return
  if (DialogBoxParamW(thisModule(), MAKEINTRESOURCEW(IDD_PANEL), IsWindow(owner) ? owner : nullptr, proc, (LPARAM)&p) < 0)
    logf(LogLevel::Error, "the control panel could not be shown (error %lu)", GetLastError());
}
