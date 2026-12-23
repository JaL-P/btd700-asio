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

// Identity of the driver.
#pragma once
#include <windows.h>
#include <unknwn.h>

inline constexpr CLSID CLSID_Btd700Asio =
    {0x7F5CCDC4, 0xD3E8, 0x41FD, {0xB8, 0x1C, 0xAD, 0xF4, 0xC3, 0xE3, 0x53, 0xF2}};
inline constexpr wchar_t kClsidText[] = L"{7F5CCDC4-D3E8-41FD-B81C-ADF4C3E353F2}";
inline constexpr char kDriverName[] = "BTD 700 ASIO";  // at most 31 characters
inline constexpr wchar_t kDriverNameW[] = L"BTD 700 ASIO";
inline constexpr long kDriverVersion = 1;


