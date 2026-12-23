import sys
d=sys.argv[1]+'/'
def ed(f,pairs):
    s=open(d+f,encoding='utf-8',newline='').read(); crlf='\r\n' in s; s=s.replace('\r\n','\n')
    for a,b in pairs:
        assert s.count(a)==1,(f,a,s.count(a)); s=s.replace(a,b)
    if crlf: s=s.replace('\n','\r\n')
    open(d+f,'w',encoding='utf-8',newline='').write(s)
ed('CMakeLists.txt',[('src/panel.cpp)','src/panel.cpp src/dongle.cpp)'),('uuid mincore','uuid mincore hid setupapi')])
ed('src/resource.h',[('#define IDC_OPENCFG 1004','#define IDC_OPENCFG 1004\n// The three mode buttons must stay consecutive, in LinkMode order.\n#define IDC_MODE_STANDARD 1005\n#define IDC_MODE_GAMING 1006\n#define IDC_MODE_BROADCAST 1007\n#define IDC_MODE_NOTE 1008')])
ed('src/panel.rc',[('300, 222','300, 268'),
('  PUSHBUTTON "Open config file", IDC_OPENCFG, 10, 200,','''  GROUPBOX "Audio link mode (stored in the dongle)", -1, 10, 190, 280, 48
  AUTORADIOBUTTON "Standard", IDC_MODE_STANDARD, 18, 203, 70, 12, WS_GROUP | WS_TABSTOP | WS_DISABLED
  AUTORADIOBUTTON "Gaming (low latency)", IDC_MODE_GAMING, 92, 203, 100, 12, WS_DISABLED
  AUTORADIOBUTTON "Broadcast", IDC_MODE_BROADCAST, 200, 203, 80, 12, WS_DISABLED
  LTEXT "Reading from the dongle...", IDC_MODE_NOTE, 18, 219, 266, 16, WS_GROUP
  PUSHBUTTON "Open config file", IDC_OPENCFG, 10, 246,'''),
('IDOK, 180, 200','IDOK, 180, 246'),('IDCANCEL, 238, 200','IDCANCEL, 238, 246'),
('FILEVERSION 1,0,0,0\nPRODUCTVERSION 1,0,0,0','FILEVERSION 1,1,0,0\nPRODUCTVERSION 1,1,0,0'),
('"FileVersion", "1.0.0.0"','"FileVersion", "1.1.0.0"'),('"ProductVersion", "1.0.0.0"','"ProductVersion", "1.1.0.0"')])
ed('src/panel.cpp',[
('// Small modal control panel: status, buffer size, microphone switch.','// Small modal control panel: status, buffer size, microphone switch, audio link mode.'),
('#include <cstdio>\n#include "log.h"','#include <cstdio>\n#include <functional>\n#include <thread>\n#include "dongle.h"\n#include "log.h"'),
('INT_PTR CALLBACK proc(','''constexpr UINT kModeRead = WM_APP + 1, kModeSet = WM_APP + 2;
constexpr wchar_t kModeHint[] = L"Changing it can interrupt the sound. In Broadcast, only headphones that have joined the broadcast can hear it.";

// The dongle can take seconds to answer, so it is only contacted from this one thread.
struct Panel {
  const PanelStatus& s;
  HANDLE cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  std::thread job;
  std::optional<LinkState> link;
  std::wstring error;
  bool changed = false;

  explicit Panel(const PanelStatus& st) : s(st) {}
  Panel(const Panel&) = delete;
  Panel& operator=(const Panel&) = delete;
  ~Panel() {
    if (cancel) SetEvent(cancel);
    if (job.joinable()) job.join();
    if (cancel) CloseHandle(cancel);
  }
  bool start(HWND h, UINT done, std::function<void()> work) {
    if (!cancel) return false;
    if (job.joinable()) job.join();
    error.clear();
    try {
      job = std::thread([h, done, work = std::move(work)] { work(); PostMessageW(h, done, 0, 0); });
    } catch (const std::exception&) { return false; }
    return true;
  }
};

void enableModes(HWND h, bool on) {
  for (int id = IDC_MODE_STANDARD; id <= IDC_MODE_BROADCAST; id++) EnableWindow(GetDlgItem(h, id), on);
}
void checkMode(HWND h, LinkMode m) {
  CheckRadioButton(h, IDC_MODE_STANDARD, IDC_MODE_BROADCAST, IDC_MODE_STANDARD + (int)m);
}
std::optional<LinkMode> chosenMode(HWND h) {
  for (int id = IDC_MODE_STANDARD; id <= IDC_MODE_BROADCAST; id++)
    if (IsDlgButtonChecked(h, id) == BST_CHECKED) return (LinkMode)(id - IDC_MODE_STANDARD);
  return {};
}

INT_PTR CALLBACK proc('''),
('      const auto& s = *(const PanelStatus*)l;\n','      Panel& p = *(Panel*)l;\n      const PanelStatus& s = p.s;\n'),
('      return TRUE;\n    }\n    case WM_COMMAND:','''      if (!p.start(h, kModeRead, [&p] { p.link = readLinkMode(p.cancel, p.error); }))
        SetDlgItemTextW(h, IDC_MODE_NOTE, L"The mode could not be read.");
      return TRUE;
    }
    case kModeRead: {
      Panel& p = *(Panel*)GetWindowLongPtrW(h, GWLP_USERDATA);
      if (p.link) checkMode(h, p.link->mode);
      enableModes(h, p.link.has_value());
      SetDlgItemTextW(h, IDC_MODE_NOTE, p.link ? kModeHint : p.error.c_str());
      return TRUE;
    }
    case kModeSet: {
      Panel& p = *(Panel*)GetWindowLongPtrW(h, GWLP_USERDATA);
      if (p.changed) { EndDialog(h, IDOK); return TRUE; }
      checkMode(h, p.link->mode);
      enableModes(h, true);
      EnableWindow(GetDlgItem(h, IDOK), TRUE);
      SetDlgItemTextW(h, IDC_MODE_NOTE, p.error.c_str());
      return TRUE;
    }
    case WM_COMMAND:'''),
('const auto& s = *(const PanelStatus*)GetWindowLongPtrW(h, GWLP_USERDATA);','Panel& p = *(Panel*)GetWindowLongPtrW(h, GWLP_USERDATA);\n        const PanelStatus& s = p.s;'),
('        EndDialog(h, IDOK);\n      } else if','''        const auto mode = chosenMode(h);
        if (p.link && mode && *mode != p.link->mode) {
          enableModes(h, false);
          EnableWindow(GetDlgItem(h, IDOK), FALSE);
          SetDlgItemTextW(h, IDC_MODE_NOTE, L"Switching mode...");
          if (p.start(h, kModeSet, [&p, m = *mode] { p.changed = setLinkMode(m, p.cancel, p.error); })) return TRUE;
          MessageBoxW(h, L"The audio link mode could not be changed.", L"BTD 700 ASIO", MB_ICONERROR);
        }
        EndDialog(h, IDOK);
      } else if'''),
('  HMODULE mod = nullptr;','  Panel p(s);  // its destructor ends the dongle thread before we return\n  HMODULE mod = nullptr;'),
('proc, (LPARAM)&s) < 0)','proc, (LPARAM)&p) < 0)'),
])
ed('installer/btd700-asio.iss',[('Source: "..\\README.md"; DestDir: "{app}"; Flags: ignoreversion','Source: "..\\README.md"; DestDir: "{app}"; Flags: ignoreversion\nSource: "..\\THIRD-PARTY-NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion')])
