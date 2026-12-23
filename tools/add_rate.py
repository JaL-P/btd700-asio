import sys
d=sys.argv[1]+'/'; out={}
def ed(f,pairs):
    s=open(d+f,encoding='utf-8',newline='').read(); crlf='\r\n' in s; s=s.replace('\r\n','\n')
    for a,b in pairs:
        assert s.count(a)==1,(f,a,s.count(a)); s=s.replace(a,b)
    out[f]=s.replace('\n','\r\n') if crlf else s
ed('src/config.h',[('  int preferredFrames = 0;','  int sampleRate = 48000;   // the rate a host finds; it can still choose another\n  int preferredFrames = 0;')])
ed('src/config.cpp',[('  std::wstring b = get(f, L"OutputBits");','''  const int rate = getInt(f, L"SampleRate", 48000, 0, 1000000);
  if (rate == 44100 || rate == 48000 || rate == 96000) c.sampleRate = rate;
  else logf(LogLevel::Error, "config: SampleRate must be 44100, 48000 or 96000, using 48000");
  std::wstring b = get(f, L"OutputBits");'''),
('      "; Default buffer size in samples.','''      "; Sample rate a program finds when it opens the driver: 44100, 48000 or 96000. It can still choose another.\\r\\n"
      "SampleRate=48000\\r\\n"
      "; Default buffer size in samples.''')])
ed('src/driver.h',[('  void disposeLocked();','  void disposeLocked();\n  void applyDefaultRate();'),
('  std::atomic<uint32_t> rate_{48000}, pendingRate_{0};','  std::atomic<uint32_t> rate_{48000}, pendingRate_{0};\n  uint32_t defaultRate_ = 0;  // last SampleRate setting applied; guarded by ctl_')])
ed('src/driver.cpp',[('ASIOBool Btd700Asio::init(void* sysHandle) try {','''// Takes over the SampleRate setting when it is new, so that it does not undo a rate the host chose. Needs ctl_ and no buffers.
void Btd700Asio::applyDefaultRate() {
  std::lock_guard g(core_->st);
  const uint32_t want = (uint32_t)core_->cfg.sampleRate;
  if (want == defaultRate_) return;
  defaultRate_ = want;
  const int i = rateIndex(want);
  if (i < 0 || !core_->dev.rateOk[i]) {
    logf(LogLevel::Error, "the default sample rate %u is not available, staying at %u", want, rate_.load());
    return;
  }
  rate_ = want;
  logf(LogLevel::Info, "default sample rate %u", want);
}

ASIOBool Btd700Asio::init(void* sysHandle) try {'''),
('  if (!worker_) worker_ = startWorker(core_);','  applyDefaultRate();\n  if (!worker_) worker_ = startWorker(core_);'),
('  if (const uint32_t r = pendingRate_.exchange(0)) rate_ = r;','  if (const uint32_t r = pendingRate_.exchange(0)) rate_ = r;\n  applyDefaultRate();')])
ed('src/resource.h',[('#define IDC_MODE_NOTE 1008','#define IDC_MODE_NOTE 1008\n#define IDC_RATE 1009')])
ed('src/panel.rc',[('300, 268','300, 287'),
('  LTEXT "Default buffer size:", -1, 10, 153, 70, 10\n  COMBOBOX IDC_FRAMES, 82, 151,','  LTEXT "Default sample rate:", -1, 10, 153, 70, 10\n  COMBOBOX IDC_RATE, 82, 151, 208, 80, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP\n  LTEXT "Default buffer size:", -1, 10, 172, 70, 10\n  COMBOBOX IDC_FRAMES, 82, 170,'),
('IDC_MIC, 10, 172,','IDC_MIC, 10, 191,'),('-1, 10, 190, 280, 48','-1, 10, 209, 280, 48'),
('STANDARD, 18, 203','STANDARD, 18, 222'),('GAMING, 92, 203','GAMING, 92, 222'),('BROADCAST, 200, 203','BROADCAST, 200, 222'),
('NOTE, 18, 219','NOTE, 18, 238'),('OPENCFG, 10, 246','OPENCFG, 10, 265'),('IDOK, 180, 246','IDOK, 180, 265'),('IDCANCEL, 238, 246','IDCANCEL, 238, 265'),
('FILEVERSION 1,1,0,0\nPRODUCTVERSION 1,1,0,0','FILEVERSION 1,2,0,0\nPRODUCTVERSION 1,2,0,0'),
('"FileVersion", "1.1.0.0"','"FileVersion", "1.2.0.0"'),('"ProductVersion", "1.1.0.0"','"ProductVersion", "1.2.0.0"')])
ed('src/panel.cpp',[('      const HWND c = GetDlgItem(h, IDC_FRAMES);\n','''      const HWND rates = GetDlgItem(h, IDC_RATE);
      for (const auto& [hz, text] : {std::pair{44100, L"44100 Hz"}, {48000, L"48000 Hz"}, {96000, L"96000 Hz (playback only, no microphone)"}}) {
        const LRESULT i = SendMessageW(rates, CB_ADDSTRING, 0, (LPARAM)text);
        SendMessageW(rates, CB_SETITEMDATA, (WPARAM)i, hz);
        if (hz == s.cfg.sampleRate) SendMessageW(rates, CB_SETCURSEL, (WPARAM)i, 0);
      }
      const HWND c = GetDlgItem(h, IDC_FRAMES);
'''),
('        bool ok = true;\n','''        const LRESULT ri = SendDlgItemMessageW(h, IDC_RATE, CB_GETCURSEL, 0, 0);
        const int rate = ri < 0 ? s.cfg.sampleRate : (int)SendDlgItemMessageW(h, IDC_RATE, CB_GETITEMDATA, (WPARAM)ri, 0);
        bool ok = true;
        if (rate != s.cfg.sampleRate) ok &= saveConfigValue(L"SampleRate", std::to_wstring(rate));
''')])
ed('test/unit.cpp',[('  printf("output disabled while playing\\n");\n','''  printf("default sample rate\\n");
  {
    ASIOSampleRate sr = 0;
    ASIOInt32 mn, mx, pref, gran;
    saveConfigValue(L"SampleRate", L"96000");
    fresh();
    H.a->getSampleRate(&sr); H.a->getBufferSize(&mn, &mx, &pref, &gran);
    check(sr == 96000 && pref == 288, "a host finds 96 kHz and 288 samples");
    check(H.a->setSampleRate(48000) == ASE_OK, "it can still choose 48 kHz");
    create(); H.a->disposeBuffers(); H.a->getSampleRate(&sr);
    check(sr == 48000, "and the setting does not undo that");
    create(); start();
    saveConfigValue(L"SampleRate", L"44100");
    check(until(5, [] { return H.resets >= 1; }), "a new setting asks a playing host for a reset");
    H.a->stop(); H.a->disposeBuffers(); H.a->getSampleRate(&sr);
    check(sr == 44100, "and applies once the buffers are gone");
    H.a->Release();
    saveConfigValue(L"SampleRate", L"12345");
    fresh(); H.a->getSampleRate(&sr); check(sr == 48000, "an invalid setting means 48 kHz"); H.a->Release();
    saveConfigValue(L"SampleRate", L"48000");
  }

  printf("output disabled while playing\\n");
'''),('  setMic(false);\n  CoInitializeEx','  setMic(false);\n  saveConfigValue(L"SampleRate", L"48000");\n  CoInitializeEx')])
ed('README.md',[('| Rate | Smallest = default |','**Default sample rate** (`SampleRate`) is the rate a program finds when it opens the driver; it can still choose another. In Voicemeeter, with "ASIO SR" on Default, this setting is meant to decide the rate of A1.\n\n| Rate | Smallest = default |'),
('**Not yet tested with this driver.**','Switching between all three modes has been used on the real dongle with firmware current in December 2026.')])
for f,s in out.items(): open(d+f,'w',encoding='utf-8',newline='').write(s)
