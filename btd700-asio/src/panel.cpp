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
struct PanelUi {
  const PanelStatus* status = nullptr;
  HFONT linkFont = nullptr;
};

PanelUi* ui(HWND h) {
  return reinterpret_cast<PanelUi*>(GetWindowLongPtrW(h, GWLP_USERDATA));
}

const wchar_t* stateText(const EndpointInfo& e) {
  switch (e.state) {
    case EpState::Active: return L"Active";
    case EpState::Disabled: return L"Disabled in Windows";
    case EpState::Unplugged: return L"Not connected";
    default: return L"Not found";
  }
}

std::wstring statusText(const PanelStatus& s) {
  wchar_t b[520];
  const double ms = 1000.0 / s.rate;
  const std::wstring note = !s.error.empty() ? std::wstring(s.error.begin(), s.error.end())
                            : s.shared && !s.cfg.forceShared
                                ? L"Exclusive mode was refused, so the delay is higher. Check 'Allow applications to take exclusive control' for this output in Windows."
                                : L"";
  std::wstring mode = !s.frames ? L"not streaming" : s.shared ? L"Windows shared mode (slower)" : L"exclusive mode";
  swprintf_s(b,
             L"%u Hz, %s%s\nBuffer: %u samples (%.1f ms) | PC delay: %.1f ms\n"
             L"Late events: %llu | Dropouts: %llu%s",
             s.rate, mode.c_str(), s.running ? L", running" : L"",
             s.frames ? s.frames : (uint32_t)s.grid.preferred, (s.frames ? s.frames : (uint32_t)s.grid.preferred) * ms,
             s.outLatency * ms, s.late, s.glitches, note.empty() ? L"" : (std::wstring(L"\n") + note).c_str());
  return b;
}

void setState(HWND h, int control, const EndpointInfo& e, bool enabled) {
  SetDlgItemTextW(h, control, enabled ? stateText(e) : L"Deactivated");
}

void setLinkFont(HWND h, int control, HFONT font) {
  SendDlgItemMessageW(h, control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
}

void openFile(HWND h, const std::wstring& path) {
  const HINSTANCE result = ShellExecuteW(h, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  if (reinterpret_cast<INT_PTR>(result) <= 32)
    MessageBoxW(h, (L"Could not open:\n" + path).c_str(), L"BTD 700 ASIO", MB_ICONERROR);
}

INT_PTR CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_INITDIALOG: {
      const auto& s = *(const PanelStatus*)l;
      auto* state = new PanelUi;
      state->status = &s;
      SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));

      SetDlgItemTextW(h, IDC_OUTPUT_STATE, stateText(s.dev.render));
      SetDlgItemTextW(h, IDC_OUTPUT_DEVICE, s.dev.render.name.empty() ? L"No BTD 700 output found" : s.dev.render.name.c_str());
      setState(h, IDC_MIC_STATE, s.dev.capture, s.cfg.enableMic);
      SetDlgItemTextW(h, IDC_MIC_DEVICE,
                      !s.cfg.enableMic ? L"Off by user setting"
                      : s.dev.capture.name.empty() ? L"No microphone endpoint found"
                      : s.dev.capture.name.c_str());
      SetDlgItemTextW(h, IDC_STATUS, s.running ? L"Driver is active" : L"Driver is not active");
      SetDlgItemTextW(h, IDC_DETAILS, statusText(s).c_str());

      ensureConfigFile();
      state->linkFont = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, TRUE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
      setLinkFont(h, IDC_CONFIG_LINK, state->linkFont);
      setLinkFont(h, IDC_LOG_LINK, state->linkFont);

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
    case WM_CTLCOLORSTATIC: {
      const HWND control = reinterpret_cast<HWND>(l);
      const int id = GetDlgCtrlID(control);
      if (id == IDC_OUTPUT_STATE || id == IDC_MIC_STATE || id == IDC_STATUS) {
        const auto* state = ui(h);
        const bool active = id == IDC_STATUS
                                ? state && state->status->running
                            : id == IDC_OUTPUT_STATE
                                ? state && state->status->dev.render.state == EpState::Active
                                : state && state->status->cfg.enableMic && state->status->dev.capture.state == EpState::Active;
        SetTextColor(reinterpret_cast<HDC>(w), active ? RGB(0, 102, 51) : RGB(176, 0, 0));
        SetBkMode(reinterpret_cast<HDC>(w), TRANSPARENT);
        return reinterpret_cast<INT_PTR>(GetSysColorBrush(COLOR_3DFACE));
      }
      if (id == IDC_CONFIG_LINK || id == IDC_LOG_LINK) {
        SetTextColor(reinterpret_cast<HDC>(w), RGB(0, 87, 183));
        SetBkMode(reinterpret_cast<HDC>(w), TRANSPARENT);
        return reinterpret_cast<INT_PTR>(GetSysColorBrush(COLOR_3DFACE));
      }
      break;
    }
    case WM_SETCURSOR: {
      const HWND control = reinterpret_cast<HWND>(w);
      const int id = GetDlgCtrlID(control);
      if (id == IDC_CONFIG_LINK || id == IDC_LOG_LINK) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
      }
      break;
    }
    case WM_COMMAND:
      if ((LOWORD(w) == IDC_CONFIG_LINK || LOWORD(w) == IDC_OPENCFG) && (HIWORD(w) == STN_CLICKED || LOWORD(w) == IDC_OPENCFG)) {
        ensureConfigFile();
        openFile(h, configPath());
      } else if (LOWORD(w) == IDC_LOG_LINK && HIWORD(w) == STN_CLICKED) {
        ensureConfigFile();
        openFile(h, logPath());
      } else if (LOWORD(w) == IDOK) {
        const auto& s = *ui(h)->status;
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
    case WM_NCDESTROY: {
      auto* state = ui(h);
      if (state) {
        if (state->linkFont) DeleteObject(state->linkFont);
        delete state;
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
      }
      break;
    }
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


