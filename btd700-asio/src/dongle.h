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

// Audio link mode, transport and codec of the BTD 700, set over its vendor HID interface.
#pragma once
#include <windows.h>
#include <array>
#include <cstdint>
#include <optional>
#include <string>

enum class LinkMode : uint8_t { Standard = 0, Gaming = 1, Broadcast = 2 };
// transport is the setting: 1 = Bluetooth Classic, 2 = LE Audio, 3 = either. connected is the one in use, 0 = none.
struct LinkState { LinkMode mode; uint8_t transport; uint8_t connected = 0; };
struct Quality { uint8_t bits; uint32_t hz; };
struct LinkInfo {
  LinkState link;
  uint8_t transports = 0;  // what the headphones support: bit 0 = Classic, bit 1 = LE Audio
  uint8_t codecs = 0;      // available codecs, one bit each, in kCodecNames order
  uint8_t codec = 0;       // the one in use, as the same kind of bit; 0 = none or unknown
  std::optional<Quality> quality;
};
inline constexpr const wchar_t* kCodecNames[] = {L"SBC", L"aptX Classic", L"aptX Adaptive", L"aptX Lossless", L"aptX Lite (QMAP)", L"LC3"};

namespace dongle {
constexpr uint8_t kReport = 0x34, kCommand = 0xFE, kReply = 0xFF, kGetMode = 1, kSetMode = 2,
                  kGetCodecs = 3, kSetCodec = 4, kGetCodec = 5, kGetQuality = 8, kGetTransports = 21;
constexpr size_t kMinReport = 7;
inline bool isReply(const uint8_t* r, size_t n, uint8_t cmd) { return n >= 4 && r[0] == kReport && r[1] == kReply && r[2] == cmd; }
inline std::optional<LinkState> parseMode(const uint8_t* r, size_t n) {
  if (n < kMinReport || !isReply(r, n, kGetMode) || r[3] < 2 || r[4] > 2) return {};
  return LinkState{(LinkMode)r[4], r[5], (uint8_t)(r[3] >= 3 ? r[6] : 0)};
}
inline std::optional<uint8_t> parseByte(const uint8_t* r, size_t n, uint8_t cmd) {
  if (n < kMinReport || !isReply(r, n, cmd) || r[3] < 1) return {};
  return r[4];
}
inline std::optional<Quality> parseQuality(const uint8_t* r, size_t n) {
  if (n < kMinReport || !isReply(r, n, kGetQuality) || r[3] < 2 || r[4] < 1 || r[4] > 2 || r[5] < 1 || r[5] > 3) return {};
  constexpr uint32_t hz[] = {44100, 48000, 96000};
  return Quality{(uint8_t)(r[4] == 1 ? 16 : 24), hz[r[5] - 1]};
}
}  // namespace dongle

// The BTD 700 that a device instance (audio or HID interface) is part of: "USB\VID_3542&PID_3001\serial", in upper case.
// Empty if there is none. Not the container ID: behind the dongle's built-in hub that belongs to the USB port.
std::wstring dongleOf(std::wstring instance);

// These block, for several seconds at worst; setting 'cancel' ends them early. On failure, error says why.
// dongle is a dongleOf() value; if it is empty there must be only one.
std::optional<LinkInfo> readLinkInfo(const std::wstring& dongle, HANDLE cancel, std::wstring& error);
bool setLink(const std::wstring& dongle, LinkState want, HANDLE cancel, std::wstring& error);
bool setCodec(const std::wstring& dongle, uint8_t codec, HANDLE cancel, std::wstring& error);  // one bit of LinkInfo::codecs
