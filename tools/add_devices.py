import sys
d=sys.argv[1]+'/'; out={}
def ed(f,pairs):
    s=open(d+f,encoding='utf-8',newline='').read(); crlf='\r\n' in s; s=s.replace('\r\n','\n')
    for a,b,*n in pairs:
        n=n[0] if n else 1
        assert s.count(a)==n,(f,a,s.count(a)); s=s.replace(a,b)
    out[f]=s.replace('\n','\r\n') if crlf else s
ed('src/config.h',[('  std::wstring renderId, captureId;','  std::wstring dongle;               // container ID of the chosen dongle, empty = automatic\n  std::wstring renderId, captureId;  // manual overrides, stronger than dongle')])
ed('src/config.cpp',[('  c.renderId = get(f, L"RenderId");','  c.dongle = get(f, L"Dongle");\n  c.renderId = get(f, L"RenderId");'),
('      ";CaptureId=\\r\\n";','      ";CaptureId=\\r\\n"\n      "; The dongle chosen in the control panel. Empty means automatic.\\r\\n"\n      ";Dongle=\\r\\n";')])
ed('src/backend.h',[('#include <string>\n','#include <string>\n#include <vector>\n'),
('enum class EpState { None, Active, Disabled, Unplugged };','enum class EpState { None, Active, Disabled, Unplugged, Missing };  // Missing: the chosen dongle is not there'),
('  EpState state = EpState::None;\n','  EpState state = EpState::None;\n  std::wstring container;  // the same for all parts of one dongle; empty if unknown\n'),
('  int64_t minPeriod = 0;                // 100 ns units, 0 = unknown\n};','''  int64_t minPeriod = 0;                // 100 ns units, 0 = unknown
  std::vector<EndpointInfo> outputs;    // one per dongle, for the control panel
  std::wstring automatic;               // container of the dongle that the automatic choice takes
};

// Best state first; among equals the Windows default. An empty container matches every dongle.
inline const EndpointInfo* bestEndpoint(const std::vector<EndpointInfo>& v, const std::wstring& container, const std::wstring& defaultId) {
  const EndpointInfo* best = nullptr;
  int bestScore = -1;
  for (const auto& e : v) {
    if (!container.empty() && _wcsicmp(e.container.c_str(), container.c_str()) != 0) continue;
    const int s = (e.state == EpState::Active ? 4 : e.state == EpState::Disabled ? 2 : 0) + (e.id == defaultId);
    if (s > bestScore) { best = &e; bestScore = s; }
  }
  return best;
}''')])
f='src/endpoints.cpp'; s=open(d+f,encoding='utf-8',newline='').read().replace('\r\n','\n')
i=s.index('// Best state first; among equals'); j=s.index('class Watcher final'); pick=s[i:j]
ed(f,[('struct Found { EndpointInfo e; GUID container{}; };\n\n',''),
('std::vector<Found> list(','std::vector<EndpointInfo> list('),('  std::vector<Found> r;','  std::vector<EndpointInfo> r;'),
('    Found f;\n    f.e.id = id;','    EndpointInfo e;\n    e.id = id;'),
('    f.e.state = mapState(st);\n    f.e.name = ','    e.state = mapState(st);\n    e.name = '),
('!contains(f.e.name,','!contains(e.name,'),('_wcsicmp(f.e.id.c_str()','_wcsicmp(e.id.c_str()'),
('v.vt == VT_CLSID && v.puuid) f.container = *v.puuid;','v.vt == VT_CLSID && v.puuid && *v.puuid != GUID{}) {\n      wchar_t g[40];\n      if (StringFromGUID2(*v.puuid, g, 40)) e.container = g;\n    }'),
('    r.push_back(std::move(f));','    r.push_back(std::move(e));'),
(pick,'''std::wstring defaultId(IMMDeviceEnumerator* en, EDataFlow flow) {
  std::wstring def;
  ComPtr<IMMDevice> d;
  LPWSTR id = nullptr;
  if (SUCCEEDED(en->GetDefaultAudioEndpoint(flow, eConsole, &d)) && SUCCEEDED(d->GetId(&id))) {
    def = id;
    CoTaskMemFree(id);
  }
  return def;
}

'''),
('''    const auto rs = list(en.Get(), eRender, c.renderId);
    const auto cs = list(en.Get(), eCapture, c.captureId);
    const Found* rf = pick(en.Get(), eRender, rs, nullptr);
    const Found* cf = pick(en.Get(), eCapture, cs, rf && c.captureId.empty() ? &rf->container : nullptr);
    if (rf) r.render = rf->e;
    if (cf) r.capture = cf->e;
''','''    const auto all = list(en.Get(), eRender, L"");
    const std::wstring def = defaultId(en.Get(), eRender);
    for (const auto& e : all) {
      const bool listed = std::any_of(r.outputs.begin(), r.outputs.end(), [&](const EndpointInfo& o) { return o.container == e.container; });
      if (!e.container.empty() && !listed) r.outputs.push_back(*bestEndpoint(all, e.container, def));
    }
    if (const auto* a = bestEndpoint(all, L"", def)) r.automatic = a->container;

    // RenderId and CaptureId are manual overrides; otherwise both directions come from the same dongle.
    const auto forced = c.renderId.empty() ? std::vector<EndpointInfo>{} : list(en.Get(), eRender, c.renderId);
    const EndpointInfo* rf = c.renderId.empty() ? bestEndpoint(all, c.dongle, def) : bestEndpoint(forced, L"", def);
    if (rf) r.render = *rf;
    else if (c.renderId.empty() && !c.dongle.empty()) r.render = {L"", L"Chosen BTD 700", EpState::Missing, c.dongle};
    const auto cs = list(en.Get(), eCapture, c.captureId);
    if (const auto* cf = bestEndpoint(cs, c.captureId.empty() ? r.render.container : L"", defaultId(en.Get(), eCapture))) r.capture = *cf;
'''),
('    case EpState::Active: break;\n','    case EpState::Missing: return "The chosen BTD 700 is not connected. Plug it in, or choose another in the control panel.";\n    case EpState::Active: break;\n')])
ed('src/dongle.h',[('On failure, error says why.','On failure, error says why.\n// container picks the dongle; if it is empty there must be only one.'),
('readLinkInfo(HANDLE cancel,','readLinkInfo(const std::wstring& container, HANDLE cancel,'),
('setLink(LinkState want, HANDLE','setLink(const std::wstring& container, LinkState want, HANDLE'),
('setCodec(uint8_t codec, HANDLE','setCodec(const std::wstring& container, uint8_t codec, HANDLE')])
ed('src/dongle.cpp',[
('bool openDongle(Device& d) {\n','''constexpr wchar_t kNotFound[] = L"The dongle's control interface was not found.";
constexpr wchar_t kSeveral[] = L"Several dongles are connected. Choose one under Dongle first.";

std::wstring containerOf(HDEVINFO set, SP_DEVINFO_DATA& dev) {
  constexpr DEVPROPKEY key = {{0x8c7ed206, 0x3f8a, 0x4827, {0xb3, 0xab, 0xae, 0x9e, 0x1f, 0xae, 0xfc, 0x6c}}, 2};  // DEVPKEY_Device_ContainerId
  DEVPROPTYPE type = 0;
  GUID g{};
  wchar_t s[40];
  if (!SetupDiGetDevicePropertyW(set, &dev, &key, &type, (PBYTE)&g, sizeof g, nullptr, 0) || type != DEVPROP_TYPE_GUID) return {};
  return StringFromGUID2(g, s, 40) ? s : L"";
}

// Never guesses between dongles: a change must not reach someone else's headphones.
bool openDongle(const std::wstring& container, Device& d, std::wstring& error) {
  error = kNotFound;
'''),
('  bool found = false;\n','  int found = 0;\n'),
('!found && SetupDiEnumDeviceInterfaces','SetupDiEnumDeviceInterfaces'),
('    if (!SetupDiGetDeviceInterfaceDetailW(set, &it, det, need, nullptr, nullptr)) continue;','    SP_DEVINFO_DATA dev{sizeof(dev)};\n    if (!SetupDiGetDeviceInterfaceDetailW(set, &it, det, need, nullptr, &dev)) continue;'),
('    if (path.find(L"vid_3542&pid_3001") != std::wstring::npos) found = openIfCommandInterface(det->DevicePath, d);\n','''    if (path.find(L"vid_3542&pid_3001") == std::wstring::npos) continue;
    if (!container.empty() && _wcsicmp(containerOf(set, dev).c_str(), container.c_str()) != 0) continue;
    if (openIfCommandInterface(det->DevicePath, d)) found++;
    if (found && !container.empty()) break;
'''),
('  return found;\n}\n\n// Finishes','  if (found > 1) { d = Device{}; error = kSeveral; }\n  if (found == 1) error.clear();\n  return found == 1;\n}\n\n// Finishes'),
('readLinkInfo(HANDLE cancel,','readLinkInfo(const std::wstring& container, HANDLE cancel,'),
('setLink(LinkState want, HANDLE','setLink(const std::wstring& container, LinkState want, HANDLE'),
('setCodec(uint8_t codec, HANDLE','setCodec(const std::wstring& container, uint8_t codec, HANDLE'),
('if (!openDongle(d)) { error = kNotFound; return','if (!openDongle(container, d, error)) return',3)])
s=out['src/dongle.cpp']; nl='\r\n' if '\r\n' in s else '\n'
s=s.replace('openDongle(container, d, error)) return {}; }','openDongle(container, d, error)) return {};').replace('openDongle(container, d, error)) return false; }','openDongle(container, d, error)) return false;')
k='constexpr wchar_t kNotFound[] = L"The dongle\'s control interface was not found.";'+nl
assert s.count(k)==2; p=s.rindex(k); out['src/dongle.cpp']=s[:p]+s[p+len(k):]
ed('src/resource.h',[('#define IDC_QUALITY 1012','#define IDC_QUALITY 1012\n#define IDC_DONGLE 1013')])
ed('src/panel.rc',[('IDC_STATUS, 10, 8, 280, 138','IDC_STATUS, 10, 8, 280, 121'),
('  LTEXT "Default sample rate:"','  LTEXT "Dongle:", -1, 10, 134, 70, 10\n  COMBOBOX IDC_DONGLE, 82, 132, 208, 100, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP\n  LTEXT "Default sample rate:"'),
('1,0,1,0','1,1,0,0',2),('"1.0.1.0"','"1.1.0.0"',2)])
ed('src/panel.cpp',[
('microphone switch, Bluetooth link.','microphone switch, dongle choice, Bluetooth link.'),
('    case EpState::Unplugged: return','    case EpState::Missing:\n    case EpState::Unplugged: return'),
('  Config saved;\n','  Config saved;\n  int shown = 0;     // the dongle item the panel opened with\n  WPARAM seq = 0;    // tells the current job\'s message from that of an abandoned one\n'),
('    if (job.joinable()) job.join();\n    error.clear();','    SetEvent(cancel);  // only a read can still be running here\n    if (job.joinable()) job.join();\n    ResetEvent(cancel);\n    error.clear();\n    seq++;'),
('[h, done, work = std::move(work)] { work(); PostMessageW(h, done, 0, 0); }','[h, done, n = seq, work = std::move(work)] { work(); PostMessageW(h, done, n, 0); }'),
('INT_PTR CALLBACK proc(','''constexpr int kAutomatic = -1, kFromConfig = -2, kMissing = -3;  // other items are indexes into Devices::outputs

void fillDongles(HWND h, Panel& p) {
  const PanelStatus& s = p.s;
  const HWND c = GetDlgItem(h, IDC_DONGLE);
  const auto label = [](const EndpointInfo& e) { return e.active() ? e.name : e.name + L", " + stateText(e); };
  const auto same = [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; };
  p.shown = !s.cfg.renderId.empty() ? kFromConfig : s.cfg.dongle.empty() ? kAutomatic : kMissing;
  std::wstring now;
  for (int i = 0; i < (int)s.dev.outputs.size(); i++) {
    const EndpointInfo& e = s.dev.outputs[i];
    if (same(e.container, s.dev.automatic)) now = L": " + e.name;
    if (p.shown == kMissing && same(e.container, s.cfg.dongle)) p.shown = i;
  }
  addItem(c, (L"Automatic" + now).c_str(), kAutomatic, p.shown == kAutomatic);
  for (int i = 0; i < (int)s.dev.outputs.size(); i++) addItem(c, label(s.dev.outputs[i]).c_str(), i, p.shown == i);
  if (p.shown == kFromConfig) addItem(c, L"Set by RenderId in the config file", kFromConfig, true);
  if (p.shown == kMissing) addItem(c, L"Chosen dongle, not connected", kMissing, true);
}

std::wstring chosenContainer(HWND h, const Panel& p) {
  const int i = chosenItem(h, IDC_DONGLE, p.shown);
  return i >= 0 ? p.s.dev.outputs[i].container : i == kAutomatic ? p.s.dev.automatic : i == kMissing ? p.s.cfg.dongle : p.s.dev.render.container;
}

// Shows the Bluetooth link of the dongle selected in the list.
void readLink(HWND h, Panel& p) {
  for (int id = IDC_MODE_STANDARD; id <= IDC_MODE_BROADCAST; id++) CheckDlgButton(h, id, BST_UNCHECKED);
  for (int id : {IDC_TRANSPORT, IDC_CODEC}) SendDlgItemMessageW(h, id, CB_RESETCONTENT, 0, 0);
  SetDlgItemTextW(h, IDC_QUALITY, L"");
  const bool ok = p.start(h, kLinkRead, [&p, dongle = chosenContainer(h, p)] { p.info = readLinkInfo(dongle, p.cancel, p.error); });
  if (!ok) { p.busy = false; p.info.reset(); }
  SetDlgItemTextW(h, IDC_MODE_NOTE, ok ? L"Reading from the dongle..." : L"The dongle could not be read.");
  enableLink(h, p);
}

INT_PTR CALLBACK proc('''),
('''      if (!p.start(h, kLinkRead, [&p] { p.info = readLinkInfo(p.cancel, p.error); }))
        SetDlgItemTextW(h, IDC_MODE_NOTE, L"The dongle could not be read.");
''','      fillDongles(h, p);\n      readLink(h, p);\n'),
('      p.busy = false;\n      if (m == kLinkSet','      if (w != p.seq) return TRUE;\n      p.busy = false;\n      if (m == kLinkSet'),
('      EnableWindow(GetDlgItem(h, IDOK), TRUE);\n','      EnableWindow(GetDlgItem(h, IDOK), TRUE);\n      EnableWindow(GetDlgItem(h, IDC_DONGLE), TRUE);\n'),
('      } else if (LOWORD(w) == IDC_OPENCFG) {','      } else if (LOWORD(w) == IDC_DONGLE && HIWORD(w) == CBN_SELCHANGE) {\n        readLink(h, *(Panel*)GetWindowLongPtrW(h, GWLP_USERDATA));\n      } else if (LOWORD(w) == IDC_OPENCFG) {'),
('        if (rate != c.sampleRate &&','''        const int item = chosenItem(h, IDC_DONGLE, p.shown);
        const std::wstring dongle = chosenContainer(h, p);
        if (item != p.shown) {  // a choice here replaces the manual overrides
          if (!c.renderId.empty()) ok &= saveConfigValue(L"RenderId", L"");
          if (!c.captureId.empty()) ok &= saveConfigValue(L"CaptureId", L"");
          ok &= saveConfigValue(L"Dongle", item == kAutomatic ? L"" : dongle);
          if (ok) p.shown = item;
        }
        if (rate != c.sampleRate &&'''),
('[&p, link, want, codec] {','[&p, dongle, link, want, codec] {'),
('setLink(want, p.cancel','setLink(dongle, want, p.cancel'),('setCodec(codec, p.cancel','setCodec(dongle, codec, p.cancel'),
('readLinkInfo(p.cancel, ignored)','readLinkInfo(dongle, p.cancel, ignored)'),
('              EnableWindow(GetDlgItem(h, IDOK), FALSE);\n','              EnableWindow(GetDlgItem(h, IDOK), FALSE);\n              EnableWindow(GetDlgItem(h, IDC_DONGLE), FALSE);\n')])
ed('test/unit.cpp',[('static void pureTests() {\n','''static void pureTests() {
  printf("choosing between dongles\\n");
  {
    const std::vector<EndpointInfo> v = {{L"a", L"A", EpState::Active, L"{AA}"}, {L"b", L"B", EpState::Active, L"{BB}"}, {L"c", L"C", EpState::Disabled, L"{CC}"}};
    check(bestEndpoint(v, L"", L"b")->id == L"b", "automatic prefers the Windows default");
    check(bestEndpoint(v, L"", L"c")->id == L"a", "but not when it is disabled");
    check(bestEndpoint(v, L"{aa}", L"b")->id == L"a", "a chosen dongle wins over the default");
    check(bestEndpoint(v, L"{CC}", L"b")->id == L"c", "even while it is disabled");
    check(!bestEndpoint(v, L"{DD}", L"b"), "a missing one is not replaced by another");
  }
''')])
ed('README.md',[('**Default sample rate** (`SampleRate`)','**Dongle** (`Dongle`) chooses which BTD 700 to use when several are connected. "Automatic" takes one that is active, preferring the Windows default output. A chosen dongle is remembered by its serial number, so it can move to another USB port, and the driver never switches to a different one if it is missing. The Bluetooth settings always apply to the dongle selected in the list. The choice applies to every program that uses the driver. **Not yet tested with two dongles.**\n\n**Default sample rate** (`SampleRate`)')])
ed('DESIGN.md',[('4. Choose render: config `RenderId` if set, else the best match','4. Choose render: config `RenderId` if set, else the dongle whose container ID is in `Dongle` (never replaced by another), else the best match'),
('all optional: `RenderId`,','all optional: `Dongle`, `RenderId`,')])
ed('CHANGELOG.md',[('## 1.0.1 (2026-12-22)','## 1.1.0 (unreleased)\n\n- A dongle list in the control panel, for PCs with more than one BTD 700. The Bluetooth settings follow the selected dongle.\n\n## 1.0.1 (2026-12-22)')])
for f,s in out.items(): open(d+f,'w',encoding='utf-8',newline='').write(s)
