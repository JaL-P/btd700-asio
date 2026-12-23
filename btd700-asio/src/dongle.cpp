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

// Protocol and HID approach from btd700-tray by phatnguyen-v1 (MIT, see THIRD-PARTY-NOTICES.txt).
// Command numbers and reply layouts were cross-checked with github.com/th4656/btd700.
// Nothing is changed except mode, transport and codec, and only when the user asks.
#include "dongle.h"
#include <objbase.h>
#include <hidsdi.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <cstring>
#include <cwchar>
#include <vector>
#include "log.h"

namespace {
struct Handle {
  HANDLE h = INVALID_HANDLE_VALUE;
  Handle() = default;
  explicit Handle(HANDLE x) : h(x) {}
  Handle(Handle&& o) noexcept : h(o.h) { o.h = INVALID_HANDLE_VALUE; }
  Handle& operator=(Handle&& o) noexcept { std::swap(h, o.h); return *this; }
  ~Handle() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); }
  explicit operator bool() const { return h && h != INVALID_HANDLE_VALUE; }
};

struct Device { Handle file; USHORT in = 0, out = 0; };

bool hasOutputReport(PHIDP_PREPARSED_DATA pd, const HIDP_CAPS& c) {
  std::vector<HIDP_VALUE_CAPS> v(c.NumberOutputValueCaps);
  USHORT n = c.NumberOutputValueCaps;
  if (n && HidP_GetValueCaps(HidP_Output, v.data(), &n, pd) == HIDP_STATUS_SUCCESS)
    for (USHORT i = 0; i < n; i++) if (v[i].ReportID == dongle::kReport) return true;
  std::vector<HIDP_BUTTON_CAPS> b(c.NumberOutputButtonCaps);
  n = c.NumberOutputButtonCaps;
  if (n && HidP_GetButtonCaps(HidP_Output, b.data(), &n, pd) == HIDP_STATUS_SUCCESS)
    for (USHORT i = 0; i < n; i++) if (b[i].ReportID == dongle::kReport) return true;
  return false;
}

bool openIfCommandInterface(const wchar_t* path, Device& d) {
  Handle f(CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr));
  PHIDP_PREPARSED_DATA pd = nullptr;
  if (!f || !HidD_GetPreparsedData(f.h, &pd)) return false;
  HIDP_CAPS c{};
  const bool ok = HidP_GetCaps(pd, &c) == HIDP_STATUS_SUCCESS && c.OutputReportByteLength >= dongle::kMinReport &&
                  c.InputReportByteLength >= dongle::kMinReport && hasOutputReport(pd, c);
  HidD_FreePreparsedData(pd);
  if (ok) { d.file = std::move(f); d.in = c.InputReportByteLength; d.out = c.OutputReportByteLength; }
  return ok;
}

constexpr wchar_t kNotFound[] = L"The dongle's control interface was not found.";
constexpr wchar_t kSeveral[] = L"Several dongles are connected. Choose one under Dongle first.";

std::wstring parentOf(const std::wstring& instance) {
  // DEVPKEY_Device_Parent, and DEVPKEY_Device_LastKnownParent for a dongle that is not plugged in
  constexpr DEVPROPKEY keys[] = {{{0x4340a6c5, 0x93fa, 0x4706, {0x97, 0x2c, 0x7b, 0x64, 0x80, 0x08, 0xa5, 0xa7}}, 8},
                                 {{0x83da6326, 0x97a6, 0x4088, {0x94, 0x53, 0xa1, 0x92, 0x3f, 0x57, 0x3b, 0x29}}, 10}};
  DEVINST dev = 0;
  if (CM_Locate_DevNodeW(&dev, (DEVINSTID_W)instance.c_str(), CM_LOCATE_DEVNODE_PHANTOM) != CR_SUCCESS) return {};
  for (const auto& k : keys) {
    wchar_t s[MAX_DEVICE_ID_LEN + 1] = L"";
    ULONG size = sizeof(s) - sizeof(wchar_t);
    DEVPROPTYPE type = 0;
    if (CM_Get_DevNode_PropertyW(dev, &k, &type, (PBYTE)s, &size, 0) == CR_SUCCESS && type == DEVPROP_TYPE_STRING) return s;
  }
  return {};
}

// Never guesses between dongles: a change must not reach someone else's headphones.
bool openDongle(const std::wstring& dongle, Device& d, std::wstring& error) {
  error = kNotFound;
  GUID g;
  HidD_GetHidGuid(&g);
  const HDEVINFO set = SetupDiGetClassDevsW(&g, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
  if (set == INVALID_HANDLE_VALUE) return false;
  int found = 0;
  SP_DEVICE_INTERFACE_DATA it{sizeof(it)};
  for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &g, i, &it); i++) {
    DWORD need = 0;
    SetupDiGetDeviceInterfaceDetailW(set, &it, nullptr, 0, &need, nullptr);
    if (need < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) continue;
    std::vector<uint8_t> buf(need);
    auto* det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W*)buf.data();
    det->cbSize = sizeof(*det);
    SP_DEVINFO_DATA dev{sizeof(dev)};
    if (!SetupDiGetDeviceInterfaceDetailW(set, &it, det, need, nullptr, &dev)) continue;
    std::wstring path = det->DevicePath;
    CharLowerW(path.data());
    if (path.find(L"vid_3542&pid_3001") == std::wstring::npos) continue;
    wchar_t inst[MAX_DEVICE_ID_LEN + 1] = L"";
    if (!dongle.empty() && (!SetupDiGetDeviceInstanceIdW(set, &dev, inst, ARRAYSIZE(inst), nullptr) ||
                            _wcsicmp(dongleOf(inst).c_str(), dongle.c_str()) != 0))
      continue;
    if (openIfCommandInterface(det->DevicePath, d)) found++;
    if (found && !dongle.empty()) break;
  }
  SetupDiDestroyDeviceInfoList(set);
  if (found > 1) { d = Device{}; error = kSeveral; }
  if (found == 1) error.clear();
  return found == 1;
}

// Finishes one overlapped transfer. The buffer is never in use once this returns.
bool finish(HANDLE f, OVERLAPPED& o, BOOL started, HANDLE cancel, ULONGLONG until, DWORD& n) {
  if (!started && GetLastError() != ERROR_IO_PENDING) return false;
  const ULONGLONG now = GetTickCount64();
  const HANDLE w[2] = {o.hEvent, cancel};
  if (WaitForMultipleObjects(2, w, FALSE, until > now ? (DWORD)(until - now) : 0) != WAIT_OBJECT_0) CancelIoEx(f, &o);
  return GetOverlappedResult(f, &o, &n, TRUE) != FALSE;
}

bool request(Device& d, uint8_t cmd, std::initializer_list<uint8_t> args, HANDLE cancel, std::vector<uint8_t>& reply) {
  const Handle ev(CreateEventW(nullptr, TRUE, FALSE, nullptr));
  if (!ev) return false;
  const ULONGLONG until = GetTickCount64() + 2000;
  std::vector<uint8_t> out(d.out);
  out[0] = dongle::kReport; out[1] = dongle::kCommand; out[2] = cmd; out[3] = (uint8_t)args.size();
  size_t k = 4;
  for (uint8_t a : args) out[k++] = a;
  OVERLAPPED o{};
  o.hEvent = ev.h;
  DWORD n = 0;
  if (!finish(d.file.h, o, WriteFile(d.file.h, out.data(), (DWORD)out.size(), nullptr, &o), cancel, until, n)) return false;
  // The dongle also sends messages of its own; skip those until our reply arrives.
  while (GetTickCount64() < until && WaitForSingleObject(cancel, 0) != WAIT_OBJECT_0) {
    reply.assign(d.in, 0);
    o = {};
    o.hEvent = ev.h;
    ResetEvent(ev.h);
    if (!finish(d.file.h, o, ReadFile(d.file.h, reply.data(), (DWORD)reply.size(), nullptr, &o), cancel, until, n)) return false;
    if (dongle::isReply(reply.data(), n, cmd)) { reply.resize(n); return true; }
  }
  return false;
}

std::optional<LinkState> query(Device& d, HANDLE cancel) {
  std::vector<uint8_t> r;
  if (!request(d, dongle::kGetMode, {}, cancel, r)) return {};
  return dongle::parseMode(r.data(), r.size());
}

uint8_t queryByte(Device& d, uint8_t cmd, HANDLE cancel) {
  std::vector<uint8_t> r;
  return request(d, cmd, {}, cancel, r) ? dongle::parseByte(r.data(), r.size(), cmd).value_or(0) : 0;
}

// Trust only what the dongle reports after a change; the link may have to reconnect first.
template <class F> bool confirmed(F done, HANDLE cancel) {
  const ULONGLONG until = GetTickCount64() + 6000;
  do {
    if (done()) return true;
  } while (WaitForSingleObject(cancel, 250) != WAIT_OBJECT_0 && GetTickCount64() < until);
  return false;
}

constexpr wchar_t kNoAnswer[] = L"The dongle did not answer.";
}  // namespace

std::wstring dongleOf(std::wstring instance) {
  for (int up = 0; up < 5 && !instance.empty(); up++) {
    CharUpperW(instance.data());
    if (instance.rfind(L"USB\\VID_3542&PID_3001\\", 0) == 0) return instance;
    instance = parentOf(instance);
  }
  return {};
}

std::optional<LinkInfo> readLinkInfo(const std::wstring& dongle, HANDLE cancel, std::wstring& error) {
  Device d;
  if (!openDongle(dongle, d, error)) return {};
  const auto link = query(d, cancel);
  if (!link) { error = kNoAnswer; return {}; }
  LinkInfo i{*link};
  i.transports = queryByte(d, dongle::kGetTransports, cancel);
  i.codecs = queryByte(d, dongle::kGetCodecs, cancel);
  i.codec = queryByte(d, dongle::kGetCodec, cancel);
  std::vector<uint8_t> r;
  if (request(d, dongle::kGetQuality, {}, cancel, r)) i.quality = dongle::parseQuality(r.data(), r.size());
  return i;
}

bool setLink(const std::wstring& dongle, LinkState want, HANDLE cancel, std::wstring& error) {
  Device d;
  if (!openDongle(dongle, d, error)) return false;
  const auto now = query(d, cancel);
  if (!now) { error = kNoAnswer; return false; }
  const auto there = [&](const std::optional<LinkState>& s) { return s && s->mode == want.mode && s->transport == want.transport; };
  if (there(now)) return true;
  std::vector<uint8_t> r;
  if (!request(d, dongle::kSetMode, {(uint8_t)want.mode, want.transport}, cancel, r)) { error = kNoAnswer; return false; }
  // Some modes bring their own transport, so only insist on it when that is what was changed.
  const bool ok = confirmed([&] {
    const auto s = query(d, cancel);
    return now->mode != want.mode ? s && s->mode == want.mode : there(s);
  }, cancel);
  logf(ok ? LogLevel::Info : LogLevel::Error, "audio link mode %d transport %d -> mode %d transport %d%s", (int)now->mode, now->transport,
       (int)want.mode, want.transport, ok ? "" : ": not confirmed");
  if (!ok) error = L"The dongle did not confirm the change. The headphones may not support it.";
  return ok;
}

bool setCodec(const std::wstring& dongle, uint8_t codec, HANDLE cancel, std::wstring& error) {
  Device d;
  if (!openDongle(dongle, d, error)) return false;
  const uint8_t before = queryByte(d, dongle::kGetCodec, cancel);
  if (before == codec) return true;
  // The direct reply is reported to be an error even when the change works, so only the codec in use counts.
  std::vector<uint8_t> r;
  request(d, dongle::kSetCodec, {codec}, cancel, r);
  const bool ok = confirmed([&] { return queryByte(d, dongle::kGetCodec, cancel) == codec; }, cancel);
  logf(ok ? LogLevel::Info : LogLevel::Error, "codec 0x%02X -> 0x%02X%s", before, codec, ok ? "" : ": not confirmed");
  if (!ok) error = L"The dongle did not confirm the codec. The headphones may not support it.";
  return ok;
}
