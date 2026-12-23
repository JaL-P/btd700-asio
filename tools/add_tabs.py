import sys
d=sys.argv[1]+'/'; out={}
def load(f):
    s=open(d+f,encoding='utf-8',newline='').read(); return s.replace('\r\n','\n'),'\r\n' in s
def put(f,s,crlf): out[f]=s.replace('\n','\r\n') if crlf else s
def ed(f,pairs):
    s,crlf=load(f)
    for a,b in pairs:
        assert s.count(a)==1,(f,a,s.count(a)); s=s.replace(a,b)
    put(f,s,crlf)

ed('src/dongle.cpp',[('#include <hidsdi.h>\n','#include <objbase.h>\n#include <hidsdi.h>\n')])

# --- resources
s,crlf=load('src/resource.h')
s=s.replace('#define IDC_STATUS 1001\n','').rstrip('\n')+'''
#define IDC_TAB 1014
#define IDC_OPENLOG 1015
#define IDC_VERSION 1016
#define IDC_ST_STATE 1020
#define IDC_ST_RATE 1021
#define IDC_ST_BUFFER 1022
#define IDC_ST_DELAY 1023
#define IDC_ST_OUTPUT 1024
#define IDC_ST_MIC 1025
#define IDC_ST_LINK 1026
#define IDC_ST_LATE 1027
#define IDC_ST_DROPOUTS 1028
#define IDC_ST_NOTE 1029
#define IDC_IN_RATES 1030
#define IDC_IN_BUFFERS 1031
#define IDC_IN_CONFIG 1032
#define IDC_IN_LOG 1033
// Tab pages, in tab order.
#define IDD_PAGE_STATUS 110
#define IDD_PAGE_SETTINGS 111
#define IDD_PAGE_INFO 112
#define IDD_PAGE_ABOUT 113
'''
put('src/resource.h',s,crlf)
s,crlf=load('src/panel.rc')
i=s.index('IDD_PANEL DIALOGEX'); j=s.index('VS_VERSION_INFO VERSIONINFO')
PAGE='''DIALOGEX 0, 0, 278, 190
STYLE DS_SETFONT | DS_CONTROL | WS_CHILD
EXSTYLE WS_EX_CONTROLPARENT
FONT 9, "Segoe UI"
BEGIN
'''
def row(y,label,id): return f'  LTEXT "{label}", -1, 14, {y}, 66, 10\n  LTEXT "", {id}, 82, {y}, 186, 10, SS_NOPREFIX | SS_ENDELLIPSIS\n'
ui='''IDD_PANEL DIALOGEX 0, 0, 300, 240
STYLE DS_SETFONT | DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU
CAPTION "BTD 700 ASIO Control Panel"
FONT 9, "Segoe UI"
BEGIN
  CONTROL "", IDC_TAB, "SysTabControl32", WS_TABSTOP | WS_CLIPSIBLINGS, 7, 7, 286, 208
  DEFPUSHBUTTON "OK", IDOK, 183, 220, 52, 15
  PUSHBUTTON "Cancel", IDCANCEL, 241, 220, 52, 15
END

IDD_PAGE_STATUS '''+PAGE+'''  GROUPBOX "ASIO", -1, 6, 4, 266, 62
'''+row(16,'State:','IDC_ST_STATE')+row(28,'Sample rate:','IDC_ST_RATE')+row(40,'Buffer:','IDC_ST_BUFFER')+row(52,'PC-side delay:','IDC_ST_DELAY')+'''  GROUPBOX "Device", -1, 6, 70, 266, 50
'''+row(82,'Output:','IDC_ST_OUTPUT')+row(94,'Microphone:','IDC_ST_MIC')+row(106,'Bluetooth link:','IDC_ST_LINK')+'''  GROUPBOX "Since playback started", -1, 6, 124, 266, 38
'''+row(136,'Late buffers:','IDC_ST_LATE')+row(148,'Dropouts:','IDC_ST_DROPOUTS')+'''  LTEXT "", IDC_ST_NOTE, 8, 165, 262, 24, SS_NOPREFIX
END

IDD_PAGE_SETTINGS '''+PAGE+'''  GROUPBOX "ASIO", -1, 6, 4, 266, 78
  LTEXT "Dongle:", -1, 14, 17, 66, 10
  COMBOBOX IDC_DONGLE, 82, 15, 184, 100, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP
  LTEXT "Default sample rate:", -1, 14, 34, 66, 10
  COMBOBOX IDC_RATE, 82, 32, 184, 80, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP
  LTEXT "Default buffer size:", -1, 14, 51, 66, 10
  COMBOBOX IDC_FRAMES, 82, 49, 184, 120, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP
  AUTOCHECKBOX "Offer the microphone (may switch the headphones to mono call quality)", IDC_MIC, 14, 66, 254, 12, WS_TABSTOP
  GROUPBOX "Bluetooth link (stored in the dongle)", -1, 6, 86, 266, 102
  AUTORADIOBUTTON "Standard", IDC_MODE_STANDARD, 14, 98, 66, 12, WS_GROUP | WS_TABSTOP | WS_DISABLED
  AUTORADIOBUTTON "Gaming (low latency)", IDC_MODE_GAMING, 82, 98, 96, 12, WS_DISABLED
  AUTORADIOBUTTON "Broadcast", IDC_MODE_BROADCAST, 186, 98, 80, 12, WS_DISABLED
  LTEXT "Transport:", -1, 14, 115, 66, 10, WS_GROUP
  COMBOBOX IDC_TRANSPORT, 82, 113, 184, 60, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP | WS_DISABLED
  LTEXT "Codec:", -1, 14, 132, 66, 10
  COMBOBOX IDC_CODEC, 82, 130, 184, 90, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP | WS_DISABLED
  LTEXT "Audio quality:", -1, 14, 148, 66, 10
  LTEXT "", IDC_QUALITY, 82, 148, 184, 10
  LTEXT "", IDC_MODE_NOTE, 14, 160, 252, 26, SS_NOPREFIX
END

IDD_PAGE_INFO '''+PAGE+'''  GROUPBOX "Capabilities", -1, 6, 4, 266, 38
'''+row(16,'Sample rates:','IDC_IN_RATES')+row(28,'Buffer sizes:','IDC_IN_BUFFERS')+'''  GROUPBOX "Good to know", -1, 6, 46, 266, 72
  LTEXT "The PC-side delay does not include Bluetooth, which the driver cannot measure.", -1, 14, 58, 252, 18
  LTEXT "While a program uses this driver in exclusive mode, other apps cannot play through the BTD 700.", -1, 14, 78, 252, 18
  LTEXT "The dongle's microphone works only at 48 kHz.", -1, 14, 98, 252, 18
  GROUPBOX "Files", -1, 6, 122, 266, 58
  LTEXT "Settings:", -1, 14, 134, 34, 10
  LTEXT "", IDC_IN_CONFIG, 50, 134, 216, 10, SS_NOPREFIX | SS_PATHELLIPSIS
  LTEXT "Log:", -1, 14, 146, 34, 10
  LTEXT "", IDC_IN_LOG, 50, 146, 216, 10, SS_NOPREFIX | SS_PATHELLIPSIS
  PUSHBUTTON "Open config file", IDC_OPENCFG, 14, 160, 72, 15
  PUSHBUTTON "Open log", IDC_OPENLOG, 92, 160, 72, 15
END

IDD_PAGE_ABOUT '''+PAGE+'''  LTEXT "BTD 700 ASIO", -1, 14, 14, 250, 10
  LTEXT "", IDC_VERSION, 14, 26, 250, 10
  LTEXT "An unofficial ASIO driver for the Sennheiser BTD 700 dongle. It is not made, supported or endorsed by Sennheiser.", -1, 14, 46, 250, 20
  LTEXT "Bluetooth controls are based on btd700-tray by phatnguyen-v1 (MIT licence) and cross-checked with th4656/btd700.", -1, 14, 74, 250, 20
  LTEXT "ASIO is a trademark and software of Steinberg Media Technologies GmbH.", -1, 14, 102, 250, 20
END

'''
put('src/panel.rc',s[:i]+ui+s[j:],crlf)

# --- panel code
s,crlf=load('src/panel.cpp')
def rep(a,b):
    global s
    assert s.count(a)==1,(a,s.count(a)); s=s.replace(a,b)
def cut(a,b,new):
    global s
    assert s.count(a)==1,(a,s.count(a)); i=s.index(a); j=s.index(b,i); s=s[:i]+new+s[j:]
rep('// Small modal control panel: status, buffer size, microphone switch, dongle choice, Bluetooth link.',
    '// Modal control panel with four tabs: Status, Settings, Info and About.')
rep('#include <shellapi.h>\n','#include <shellapi.h>\n#include <commctrl.h>\n#include <uxtheme.h>\n')
cut('std::wstring statusText(','constexpr UINT kLinkRead','''enum Page { kStatus, kSettings, kInfo, kAbout, kPages };
constexpr const wchar_t* kTabNames[kPages] = {L"Status", L"Settings", L"Info", L"About"};

template <class... A> void setText(HWND page, int id, const wchar_t* fmt, A... a) {
  wchar_t b[600];
  _snwprintf_s(b, _TRUNCATE, fmt, a...);
  SetDlgItemTextW(page, id, b);
}

void fillStatus(HWND h, const PanelStatus& s) {
  const double ms = 1000.0 / s.rate;
  const uint32_t frames = s.frames ? s.frames : (uint32_t)s.grid.preferred;
  setText(h, IDC_ST_STATE, L"%s", !s.frames ? L"Not active" : !s.running ? L"Ready, not playing" : s.shared ? L"Active, Windows shared mode (slower)" : L"Active, exclusive mode");
  setText(h, IDC_ST_RATE, L"%u Hz", s.rate);
  setText(h, IDC_ST_BUFFER, L"%u samples (%.1f ms)", frames, frames * ms);
  setText(h, IDC_ST_DELAY, L"%.1f ms, Bluetooth not included", s.outLatency * ms);
  setText(h, IDC_ST_OUTPUT, L"%s, %s", s.dev.render.name.c_str(), stateText(s.dev.render));
  if (s.cfg.enableMic) setText(h, IDC_ST_MIC, L"%s, %s", s.dev.capture.name.c_str(), stateText(s.dev.capture));
  else setText(h, IDC_ST_MIC, L"Switched off");
  setText(h, IDC_ST_LATE, L"%llu", s.late);
  setText(h, IDC_ST_DROPOUTS, L"%llu", s.glitches);
  if (!s.error.empty()) SetDlgItemTextW(h, IDC_ST_NOTE, std::wstring(s.error.begin(), s.error.end()).c_str());
  else if (s.shared && !s.cfg.forceShared)
    SetDlgItemTextW(h, IDC_ST_NOTE, L"Exclusive mode was refused, so the delay is higher. Check 'Allow applications to take exclusive control' for this output in Windows.");
}

std::wstring logPath() { return dataDir() + L"\\\\logs\\\\btd700asio.log"; }

void fillInfo(HWND h, const PanelStatus& s) {
  std::wstring rates;
  for (uint32_t r : {44100u, 48000u, 96000u})
    if (s.dev.rateOk[rateIndex(r)]) rates += (rates.empty() ? L"" : L", ") + std::to_wstring(r);
  setText(h, IDC_IN_RATES, L"%s Hz", rates.c_str());
  setText(h, IDC_IN_BUFFERS, L"%d to %d samples in steps of %d, at %u Hz", s.grid.min, s.grid.max, s.grid.step, s.rate);
  SetDlgItemTextW(h, IDC_IN_CONFIG, configPath().c_str());
  SetDlgItemTextW(h, IDC_IN_LOG, logPath().c_str());
}

HMODULE thisModule() {
  HMODULE mod = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&thisModule, &mod);
  return mod;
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
  if (VerQueryValueW(copy.data(), L"\\\\", (void**)&v, &len) && len >= sizeof *v)
    setText(h, IDC_VERSION, L"Version %u.%u.%u", HIWORD(v->dwFileVersionMS), LOWORD(v->dwFileVersionMS), HIWORD(v->dwFileVersionLS));
}

''')
rep('  Config saved;\n','  Config saved;\n  HWND page[kPages] = {};\n')
# link summary on the Status tab
rep('void fillLink(HWND h, const Panel& p) {','''// The Status tab describes the dongle in use, not one that is only being looked at in the list.
void showLinkStatus(HWND h, const Panel& p) {
  if (chosenItem(h, IDC_DONGLE, p.shown) != p.shown) return;
  if (!p.info) { setText(p.page[kStatus], IDC_ST_LINK, L"Not available"); return; }
  constexpr const wchar_t* modes[] = {L"Standard", L"Gaming", L"Broadcast"};
  std::wstring t = modes[(int)p.info->link.mode];
  for (int b = 0; b < (int)std::size(kCodecNames); b++) if (p.info->codec == (1 << b)) t += std::wstring(L", ") + kCodecNames[b];
  wchar_t q[40] = L"";
  if (p.info->quality) swprintf_s(q, L", %d-bit, %g kHz", p.info->quality->bits, p.info->quality->hz / 1000.0);
  setText(p.page[kStatus], IDC_ST_LINK, L"%s%s", t.c_str(), q);
}

void fillLink(HWND h, const Panel& p) {''')
rep('    SetDlgItemTextW(h, IDC_QUALITY, q);\n  }\n  enableLink(h, p);','    SetDlgItemTextW(h, IDC_QUALITY, q);\n  }\n  showLinkStatus(h, p);\n  enableLink(h, p);')
i=s.index('INT_PTR CALLBACK proc('); body=s[i:]
def grab(a,b):
    x=body.index(a); return body[x:body.index(b,x)]
init=grab('      CheckDlgButton(h, IDC_MIC','      return TRUE;')
apply=grab('        Config& c = p.saved;','        EndDialog(h, IDOK);\n      } else if (LOWORD(w) == IDCANCEL)')
ded=lambda t,n: ''.join(l[n:] if l.startswith(' '*n) else l for l in t.splitlines(True))
init=ded(init,4); apply=ded(apply,6)
def one(t,a,b):
    assert t.count(a)==1,(a,t.count(a)); return t.replace(a,b)
apply=one(apply,'MB_ICONERROR); return TRUE; }','MB_ICONERROR); return false; }')
apply=one(apply,'EnableWindow(GetDlgItem(h, IDOK), FALSE);','EnableWindow(GetDlgItem(GetParent(h), IDOK), FALSE);')
apply=one(apply,'        return TRUE;\n','        selectPage(GetParent(h), p, kSettings);  // progress and errors appear there\n        return false;\n')
s=s[:i]+'''void selectPage(HWND main, const Panel& p, int n) {
  SendDlgItemMessageW(main, IDC_TAB, TCM_SETCURSEL, (WPARAM)n, 0);
  for (int i = 0; i < kPages; i++) ShowWindow(p.page[i], i == n ? SW_SHOW : SW_HIDE);
}

void initSettings(HWND h, Panel& p) {
  const PanelStatus& s = p.s;
'''+init+'''}

// Saves the Settings tab. Returns false while the panel has to stay open.
bool applySettings(HWND h, Panel& p) {
'''+apply+'''  return true;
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
    case kLinkRead:
    case kLinkSet:
      if (w != p.seq) return TRUE;
      p.busy = false;
      if (m == kLinkSet && p.changed) { EndDialog(GetParent(h), IDOK); return TRUE; }
      fillLink(h, p);
      EnableWindow(GetDlgItem(GetParent(h), IDOK), TRUE);
      EnableWindow(GetDlgItem(h, IDC_DONGLE), TRUE);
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
        ShellExecuteW(h, L"open", configPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      } else if (id == IDC_OPENLOG) {
        ShellExecuteW(h, L"open", logPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      }
      return TRUE;
    }
  }
  return FALSE;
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
      fillStatus(p.page[kStatus], p.s);
      SetDlgItemTextW(p.page[kStatus], IDC_ST_LINK, L"Reading from the dongle...");
      fillInfo(p.page[kInfo], p.s);
      fillAbout(p.page[kAbout]);
      initSettings(p.page[kSettings], p);
      selectPage(h, p, kStatus);
      SetFocus(tab);
      return FALSE;
    }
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
  const INITCOMMONCONTROLSEX icc{sizeof icc, ICC_TAB_CLASSES | ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);
  Panel p(s);  // its destructor ends the dongle thread before we return
  if (DialogBoxParamW(thisModule(), MAKEINTRESOURCEW(IDD_PANEL), IsWindow(owner) ? owner : nullptr, proc, (LPARAM)&p) < 0)
    logf(LogLevel::Error, "the control panel could not be shown (error %lu)", GetLastError());
}
'''
put('src/panel.cpp',s,crlf)

ed('src/dllmain.cpp',[('static HMODULE g_module;','''// Goes into the DLL's manifest (resource 2), which the control panel activates for its own windows.
#pragma comment(linker, "\\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\\"")

static HMODULE g_module;''')])
ed('CMakeLists.txt',[('hid setupapi)','hid setupapi comctl32 uxtheme version)')])
ed('CHANGELOG.md',[('## 1.1.0 (unreleased)\n\n','## 1.1.0 (unreleased)\n\n- The control panel has four tabs: Status, Settings, Info and About.\n')])
ed('README.md',[('Use the driver\'s control panel, or edit','Use the Settings tab of the driver\'s control panel, or edit')])
ed('DESIGN.md',[('It shows device, mode, buffer, PC-side delay with the Bluetooth note, counters and last error, sets the default buffer size and `EnableMic`, and opens `config.ini`.','Tabs: Status (device, mode, buffer, PC-side delay, link, counters and last error, as they were when it opened), Settings, Info (capabilities, files) and About. OK applies the Settings tab.')])
for f,t in out.items(): open(d+f,'w',encoding='utf-8',newline='').write(t)
