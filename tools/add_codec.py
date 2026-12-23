import sys
d=sys.argv[1]+'/'; out={}
def load(f):
    s=open(d+f,encoding='utf-8',newline='').read(); return s.replace('\r\n','\n'),'\r\n' in s
def ed(f,pairs):
    s,crlf=load(f)
    for a,b in pairs:
        assert s.count(a)==1,(f,a,s.count(a)); s=s.replace(a,b)
    out[f]=s.replace('\n','\r\n') if crlf else s
def cut(f,a,b):  # text from a up to b
    s,_=load(f); i=s.index(a); return s[i:s.index(b,i)]
ed('src/dongle.h',[
('// Audio link mode of the BTD 700, set','// Audio link mode, transport and codec of the BTD 700, set'),
('// transport: 1 = Bluetooth Classic, 2 = LE Audio\n','''// transport: 1 = Bluetooth Classic, 2 = LE Audio
struct Quality { uint8_t bits; uint32_t hz; };
struct LinkInfo {
  LinkState link;
  uint8_t transports = 0;  // what the headphones support: bit 0 = Classic, bit 1 = LE Audio
  uint8_t codecs = 0;      // available codecs, one bit each, in kCodecNames order
  uint8_t codec = 0;       // the one in use, as the same kind of bit; 0 = none or unknown
  std::optional<Quality> quality;
};
inline constexpr const wchar_t* kCodecNames[] = {L"SBC", L"aptX Classic", L"aptX Adaptive", L"aptX Lossless", L"aptX Lite (QMAP)", L"LC3"};
'''),
('kGetMode = 1, kSetMode = 2;','kGetMode = 1, kSetMode = 2,\n                  kGetCodecs = 3, kSetCodec = 4, kGetCodec = 5, kGetQuality = 8, kGetTransports = 21;'),
('}  // namespace dongle\n','''inline std::optional<uint8_t> parseByte(const uint8_t* r, size_t n, uint8_t cmd) {
  if (n < kMinReport || !isReply(r, n, cmd) || r[3] < 1) return {};
  return r[4];
}
inline std::optional<Quality> parseQuality(const uint8_t* r, size_t n) {
  if (n < kMinReport || !isReply(r, n, kGetQuality) || r[3] < 2 || r[4] < 1 || r[4] > 2 || r[5] < 1 || r[5] > 3) return {};
  constexpr uint32_t hz[] = {44100, 48000, 96000};
  return Quality{(uint8_t)(r[4] == 1 ? 16 : 24), hz[r[5] - 1]};
}
}  // namespace dongle
'''),
('// Both block for up to a few seconds;','// These block, for several seconds at worst;'),
('std::optional<LinkState> readLinkMode(HANDLE cancel, std::wstring& error);\nbool setLinkMode(LinkMode mode, HANDLE cancel, std::wstring& error);',
'''std::optional<LinkInfo> readLinkInfo(HANDLE cancel, std::wstring& error);
bool setLink(LinkState want, HANDLE cancel, std::wstring& error);
bool setCodec(uint8_t codec, HANDLE cancel, std::wstring& error);  // one bit of LinkInfo::codecs''')])
s,_=load('src/dongle.cpp'); tail=s[s.index('std::optional<LinkState> readLinkMode('):]
ed('src/dongle.cpp',[
('// Only two commands are used: read the mode, and set the mode while keeping the current transport.','// Command numbers and reply layouts were cross-checked with github.com/th4656/btd700.\n// Nothing is changed except mode, transport and codec, and only when the user asks.'),
('constexpr wchar_t kNotFound[]','''uint8_t queryByte(Device& d, uint8_t cmd, HANDLE cancel) {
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

constexpr wchar_t kNotFound[]'''),
(tail,'''std::optional<LinkInfo> readLinkInfo(HANDLE cancel, std::wstring& error) {
  Device d;
  if (!openDongle(d)) { error = kNotFound; return {}; }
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

bool setLink(LinkState want, HANDLE cancel, std::wstring& error) {
  Device d;
  if (!openDongle(d)) { error = kNotFound; return false; }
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

bool setCodec(uint8_t codec, HANDLE cancel, std::wstring& error) {
  Device d;
  if (!openDongle(d)) { error = kNotFound; return false; }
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
''')])
ed('src/resource.h',[('#define IDC_RATE 1009','#define IDC_RATE 1009\n#define IDC_TRANSPORT 1010\n#define IDC_CODEC 1011\n#define IDC_QUALITY 1012')])
ed('src/panel.rc',[('300, 287','300, 335'),
('"Audio link mode (stored in the dongle)", -1, 10, 209, 280, 48','"Bluetooth link (stored in the dongle)", -1, 10, 209, 280, 96'),
('  LTEXT "Reading from the dongle...", IDC_MODE_NOTE, 18, 238, 266, 16, WS_GROUP\n','''  LTEXT "Transport:", -1, 18, 240, 60, 10, WS_GROUP
  COMBOBOX IDC_TRANSPORT, 82, 238, 200, 60, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP | WS_DISABLED
  LTEXT "Codec:", -1, 18, 257, 60, 10
  COMBOBOX IDC_CODEC, 82, 255, 200, 90, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP | WS_DISABLED
  LTEXT "Audio quality:", -1, 18, 273, 60, 10
  LTEXT "", IDC_QUALITY, 82, 273, 200, 10
  LTEXT "Reading from the dongle...", IDC_MODE_NOTE, 18, 286, 266, 17
'''),
('OPENCFG, 10, 265','OPENCFG, 10, 313'),('IDOK, 180, 265','IDOK, 180, 313'),('IDCANCEL, 238, 265','IDCANCEL, 238, 313'),
('FILEVERSION 1,2,0,0\nPRODUCTVERSION 1,2,0,0','FILEVERSION 1,3,0,0\nPRODUCTVERSION 1,3,0,0'),
('"FileVersion", "1.2.0.0"','"FileVersion", "1.3.0.0"'),('"ProductVersion", "1.2.0.0"','"ProductVersion", "1.3.0.0"')])
P='src/panel.cpp'
ed(P,[
('microphone switch, audio link mode.','microphone switch, Bluetooth link.'),
('constexpr UINT kModeRead = WM_APP + 1, kModeSet = WM_APP + 2;','constexpr UINT kLinkRead = WM_APP + 1, kLinkSet = WM_APP + 2;'),
('L"Changing it can interrupt the sound. In Broadcast, only headphones that have joined the broadcast can hear it."','L"Changes can interrupt the sound. Transport and codec can be changed in Standard mode. Broadcast is heard only by headphones that joined it."'),
('  std::optional<LinkState> link;\n  std::wstring error;\n  bool changed = false;\n\n  explicit Panel(const PanelStatus& st) : s(st) {}',
'''  std::optional<LinkInfo> info;  // belongs to the job while busy
  std::wstring error;
  bool changed = false, busy = false;
  Config saved;

  explicit Panel(const PanelStatus& st) : s(st), saved(st.cfg) {}'''),
('    } catch (const std::exception&) { return false; }\n    return true;','    } catch (const std::exception&) { return false; }\n    busy = true;\n    return true;'),
(cut(P,'void enableModes(','void checkMode('),''),
('INT_PTR CALLBACK proc(','''LRESULT addItem(HWND c, const wchar_t* text, int data, bool select) {
  const LRESULT i = SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)text);
  SendMessageW(c, CB_SETITEMDATA, (WPARAM)i, data);
  if (select) SendMessageW(c, CB_SETCURSEL, (WPARAM)i, 0);
  return i;
}
int chosenItem(HWND h, int id, int none) {
  const LRESULT i = SendDlgItemMessageW(h, id, CB_GETCURSEL, 0, 0);
  return i < 0 ? none : (int)SendDlgItemMessageW(h, id, CB_GETITEMDATA, (WPARAM)i, 0);
}

// Transport and codec can be chosen only in Standard mode, and the codec list is valid only for the current link.
void enableLink(HWND h, const Panel& p) {
  const bool on = !p.busy && p.info;
  const bool standard = on && chosenMode(h) == LinkMode::Standard;
  for (int id = IDC_MODE_STANDARD; id <= IDC_MODE_BROADCAST; id++) EnableWindow(GetDlgItem(h, id), on);
  EnableWindow(GetDlgItem(h, IDC_TRANSPORT), standard && p.info->transports);
  EnableWindow(GetDlgItem(h, IDC_CODEC), standard && p.info->codecs && p.info->link.mode == LinkMode::Standard &&
                                             chosenItem(h, IDC_TRANSPORT, p.info->link.transport) == p.info->link.transport);
}

void fillLink(HWND h, const Panel& p) {
  if (p.info) {
    const LinkInfo& i = *p.info;
    checkMode(h, i.link.mode);
    const HWND t = GetDlgItem(h, IDC_TRANSPORT), c = GetDlgItem(h, IDC_CODEC);
    SendMessageW(t, CB_RESETCONTENT, 0, 0);
    if ((i.transports & 1) || i.link.transport == 1) addItem(t, L"Bluetooth Classic", 1, i.link.transport == 1);
    if ((i.transports & 2) || i.link.transport == 2) addItem(t, L"LE Audio", 2, i.link.transport == 2);
    SendMessageW(c, CB_RESETCONTENT, 0, 0);
    for (int b = 0; b < (int)std::size(kCodecNames); b++)
      if ((i.codecs | i.codec) & (1 << b)) addItem(c, kCodecNames[b], 1 << b, i.codec == (1 << b));
    wchar_t q[60] = L"not reported";
    if (i.quality) swprintf_s(q, L"%d-bit, %g kHz (reported by the dongle)", i.quality->bits, i.quality->hz / 1000.0);
    SetDlgItemTextW(h, IDC_QUALITY, q);
  }
  enableLink(h, p);
}

INT_PTR CALLBACK proc('''),
(cut(P,"      if (!p.start(h, kModeRead",'    case WM_COMMAND:'),'''      if (!p.start(h, kLinkRead, [&p] { p.info = readLinkInfo(p.cancel, p.error); }))
        SetDlgItemTextW(h, IDC_MODE_NOTE, L"The dongle could not be read.");
      return TRUE;
    }
    case kLinkRead:
    case kLinkSet: {
      Panel& p = *(Panel*)GetWindowLongPtrW(h, GWLP_USERDATA);
      p.busy = false;
      if (m == kLinkSet && p.changed) { EndDialog(h, IDOK); return TRUE; }
      fillLink(h, p);
      EnableWindow(GetDlgItem(h, IDOK), TRUE);
      SetDlgItemTextW(h, IDC_MODE_NOTE, p.error.empty() ? kModeHint : p.error.c_str());
      return TRUE;
    }
'''),
('      if (LOWORD(w) == IDC_OPENCFG) {','''      if ((LOWORD(w) >= IDC_MODE_STANDARD && LOWORD(w) <= IDC_MODE_BROADCAST) || (LOWORD(w) == IDC_TRANSPORT && HIWORD(w) == CBN_SELCHANGE)) {
        enableLink(h, *(Panel*)GetWindowLongPtrW(h, GWLP_USERDATA));
      } else if (LOWORD(w) == IDC_OPENCFG) {'''),
(cut(P,'        const PanelStatus& s = p.s;\n        const bool mic','        EndDialog(h, IDOK);\n      } else if'),'''        Config& c = p.saved;
        const bool mic = IsDlgButtonChecked(h, IDC_MIC) == BST_CHECKED;
        const int f = chosenItem(h, IDC_FRAMES, c.preferredFrames), rate = chosenItem(h, IDC_RATE, c.sampleRate);
        bool ok = true;
        if (rate != c.sampleRate && (ok &= saveConfigValue(L"SampleRate", std::to_wstring(rate)))) c.sampleRate = rate;
        if (mic != c.enableMic && (ok &= saveConfigValue(L"EnableMic", mic ? L"1" : L"0"))) c.enableMic = mic;
        if (f != c.preferredFrames && (ok &= saveConfigValue(L"PreferredFrames", std::to_wstring(f)))) c.preferredFrames = f;
        if (!ok) { MessageBoxW(h, L"The settings could not be saved.", L"BTD 700 ASIO", MB_ICONERROR); return TRUE; }
        if (!p.busy && p.info) {
          const LinkState now = p.info->link;
          LinkState want = now;
          want.mode = chosenMode(h).value_or(now.mode);
          if (IsWindowEnabled(GetDlgItem(h, IDC_TRANSPORT))) want.transport = (uint8_t)chosenItem(h, IDC_TRANSPORT, now.transport);
          const uint8_t codec = IsWindowEnabled(GetDlgItem(h, IDC_CODEC)) ? (uint8_t)chosenItem(h, IDC_CODEC, p.info->codec) : p.info->codec;
          const bool link = want.mode != now.mode || want.transport != now.transport;
          if (link || codec != p.info->codec) {
            if (p.start(h, kLinkSet, [&p, link, want, codec] {
                  p.changed = link ? setLink(want, p.cancel, p.error) : setCodec(codec, p.cancel, p.error);
                  std::wstring ignored;
                  if (!p.changed) if (auto i = readLinkInfo(p.cancel, ignored)) p.info = i;
                })) {
              enableLink(h, p);
              EnableWindow(GetDlgItem(h, IDOK), FALSE);
              SetDlgItemTextW(h, IDC_MODE_NOTE, L"Changing the Bluetooth link...");
              return TRUE;
            }
            MessageBoxW(h, L"The Bluetooth link could not be changed.", L"BTD 700 ASIO", MB_ICONERROR);
          }
        }
''')])
ed('test/unit.cpp',[('"invalid replies are rejected");\n','''"invalid replies are rejected");
    const uint8_t q48[8] = {0x34, 0xFF, 8, 2, 2, 2}, q44[8] = {0x34, 0xFF, 8, 2, 1, 1}, q96[8] = {0x34, 0xFF, 8, 2, 2, 3}, qBad[8] = {0x34, 0xFF, 8, 2, 3, 1};
    const auto a = dongle::parseQuality(q48, 8), b = dongle::parseQuality(q44, 8), c = dongle::parseQuality(q96, 8);
    check(a && a->bits == 24 && a->hz == 48000 && b && b->bits == 16 && b->hz == 44100 && c && c->bits == 24 && c->hz == 96000, "audio quality is bit depth, then rate");
    check(!dongle::parseQuality(qBad, 8) && !dongle::parseQuality(good, 8), "an invalid quality is rejected");
    const uint8_t codecs[8] = {0x34, 0xFF, 3, 1, 7};
    check(dongle::parseByte(codecs, 8, dongle::kGetCodecs) == 7 && !dongle::parseByte(codecs, 8, dongle::kGetCodec), "a codec list is read");
''')])
ed('README.md',[('### Audio link mode','### Bluetooth link'),
("The dongle's current transport (Bluetooth Classic or LE Audio) is kept. ",''),
('The command is not documented by Sennheiser. It comes from','In Standard mode it can also change the transport (Bluetooth Classic or LE Audio) and the codec, from those the dongle offers for the connected headphones. After changing mode or transport, open the panel again to choose a codec. "Audio quality" is what the dongle reports; whether that describes the USB input or the Bluetooth link is not known. **Transport, codec and audio quality are not yet tested on the real dongle.** Close the Sennheiser app while using these controls.\n\nThe commands are not documented by Sennheiser. They come from'),
('`THIRD-PARTY-NOTICES.txt`) and a firmware update could break it.','`THIRD-PARTY-NOTICES.txt`), cross-checked with [th4656/btd700](https://github.com/th4656/btd700), and a firmware update could break them.')])
for f,s in out.items(): open(d+f,'w',encoding='utf-8',newline='').write(s)
