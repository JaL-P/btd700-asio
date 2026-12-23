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

// Small modal control panel: status, buffer size, microphone switch.
#include "panel.h"
#include <shellapi.h>
#include <cstdio>
#include "log.h"
#include "resource.h"

namespace {
const wchar_t* stateText(const EndpointInfo& e) {
  switch (e.state) {
    case EpState::Active: return L"active";
    case EpState::Disabled: return L"disabled in Windows";
    case EpState::Unplugged: return L"not connected";
    default: return L"not found";
  }
}

std::wstring statusText(const PanelStatus& s) {
  wchar_t b[1400];
  const double ms = 1000.0 / s.rate;
  const std::wstring note = !s.error.empty() ? std::wstring(s.error.begin(), s.error.end())
                            : s.shared && !s.cfg.forceShared
                                ? L"Exclusive mode was refused, so the delay is higher. Check 'Allow applications to take exclusive control' for this output in Windows."
                                : L"";
  std::wstring mode = !s.frames ? L"not streaming" : s.shared ? L"Windows shared mode (slower)" : L"exclusive mode";
  swprintf_s(b,
             L"Output: %s, %s\nMicrophone: %s, %s\n\n%u Hz, %s%s\nBuffer: %u samples (%.1f ms)\n"
             L"Delay on the PC side: output %.1f ms\nThe Bluetooth link adds its own delay, which the driver cannot measure.\n\n"
             L"Late events: %llu, dropouts: %llu\n%s\n\nWhile a program uses this driver, other apps cannot play through the BTD 700.",
             s.dev.render.name.c_str(), stateText(s.dev.render), s.dev.capture.name.c_str(),
             s.cfg.enableMic ? stateText(s.dev.capture) : L"switched off", s.rate, mode.c_str(), s.running ? L", running" : L"",
             s.frames ? s.frames : (uint32_t)s.grid.preferred, (s.frames ? s.frames : (uint32_t)s.grid.preferred) * ms,
             s.outLatency * ms, s.late, s.glitches,
             note.c_str());
  return b;
}

INT_PTR CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_INITDIALOG: {
      const auto& s = *(const PanelStatus*)l;
      SetWindowLongPtrW(h, GWLP_USERDATA, l);
      SetDlgItemTextW(h, IDC_STATUS, statusText(s).c_str());
      CheckDlgButton(h, IDC_MIC, s.cfg.enableMic ? BST_CHECKED : BST_UNCHECKED);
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
      return TRUE;
    }
    case WM_COMMAND:
      if (LOWORD(w) == IDC_OPENCFG) {
        ensureConfigFile();
        ShellExecuteW(h, L"open", configPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      } else if (LOWORD(w) == IDOK) {
        const auto& s = *(const PanelStatus*)GetWindowLongPtrW(h, GWLP_USERDATA);
        const bool mic = IsDlgButtonChecked(h, IDC_MIC) == BST_CHECKED;
        const LRESULT i = SendDlgItemMessageW(h, IDC_FRAMES, CB_GETCURSEL, 0, 0);
        const int f = i < 0 ? s.cfg.preferredFrames : (int)SendDlgItemMessageW(h, IDC_FRAMES, CB_GETITEMDATA, (WPARAM)i, 0);
        bool ok = true;
        if (mic != s.cfg.enableMic) ok &= saveConfigValue(L"EnableMic", mic ? L"1" : L"0");
        if (f != s.cfg.preferredFrames) ok &= saveConfigValue(L"PreferredFrames", std::to_wstring(f));
        if (!ok) { MessageBoxW(h, L"The settings could not be saved.", L"BTD 700 ASIO", MB_ICONERROR); return TRUE; }
        EndDialog(h, IDOK);
      } else if (LOWORD(w) == IDCANCEL) {
        EndDialog(h, IDCANCEL);
      }
      return TRUE;
  }
  return FALSE;
}
}  // namespace

void showPanel(HWND owner, const PanelStatus& s) {
  HMODULE mod = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&proc, &mod);
  if (DialogBoxParamW(mod, MAKEINTRESOURCEW(IDD_PANEL), IsWindow(owner) ? owner : nullptr, proc, (LPARAM)&s) < 0)
    logf(LogLevel::Error, "the control panel could not be shown (error %lu)", GetLastError());
}


