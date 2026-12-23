// Conversion, FIFO, sizes, and the whole driver on a simulated device: loss and recovery, busy output,
// hosts that never or irregularly call outputReady, mic phase, releases at awkward moments.
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>
#include "driver.h"
#include "log.h"

static int g_fail = 0, g_ok = 0;
static void check(bool ok, const char* what) {
  if (!ok) printf("  FAIL %s\n", what); else printf("  ok   %s\n", what);
  ok ? g_ok++ : g_fail++;
}
template <class F> static bool until(double sec, F f) {
  const ULONGLONG end = GetTickCount64() + (ULONGLONG)(sec * 1000);
  while (GetTickCount64() < end) { if (f()) return true; Sleep(2); }
  return f();
}

// ---- simulated device ----
struct Sim {
  std::atomic<EpState> render{EpState::Active}, capture{EpState::Active};
  std::atomic<HRESULT> openHr{S_OK}, bufferHr{S_OK};
  std::atomic<bool> stall{false}, micStall{false}, shared{false};
  std::atomic<double> micPhaseMs{1.5}, micJitterMs{0};
  std::atomic<int> renderOpen{0}, captureOpen{0}, underruns{0};
  std::atomic<int64_t> events{0};
  struct W { int32_t v; int64_t ev; };
  std::mutex m;
  std::vector<W> written;
  std::function<void(bool)> changed;
  void notify() { std::function<void(bool)> f; { std::lock_guard g(m); f = changed; } if (f) f(false); }
} S;

struct SimStream final : IDeviceStream {
  StreamInfo i;
  bool cap; uint32_t rate;
  HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  std::thread th;
  std::atomic<bool> run{false};
  std::vector<uint8_t> buf;
  std::atomic<int> queued{0};       // capture packets waiting
  std::atomic<int64_t> fill{0};     // shared render
  int16_t counter = 0;
  std::vector<int16_t> pkt;
  SimStream(bool c, uint32_t r, uint32_t n) : cap(c), rate(r) {
    i.shared = S.shared; i.fmt = c ? SampleFmt::Pcm16 : SampleFmt::Pcm24;
    i.period = i.shared ? rate / 100 : n; i.bufferFrames = i.shared ? 2 * i.period + 2 * n : n;
    buf.resize(i.bufferFrames * 6); pkt.resize(i.period);
    (c ? S.captureOpen : S.renderOpen)++;
  }
  ~SimStream() override { stop(); CloseHandle(ev); (cap ? S.captureOpen : S.renderOpen)--; }
  const StreamInfo& info() const override { return i; }
  HANDLE event() const override { return ev; }
  HRESULT start() override {
    run = true;
    th = std::thread([this] {
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
      HANDLE t = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
      static const int64_t epoch = qpcNow();
      const double per = 1000.0 * i.period / rate;
      double next = std::ceil(qpcMs(qpcNow() - epoch) / per) * per + (cap ? per - S.micPhaseMs : 0);
      if (!cap) { SetEvent(ev); S.events++; next += 2 * per; }  // the start-up quirk: early first event, late second one
      unsigned k = 0;
      while (run) {
        const double j = cap && (++k & 1) ? S.micJitterMs.load() : 0;
        const double w = next + j - qpcMs(qpcNow() - epoch);
        if (w > 0) { LARGE_INTEGER d; d.QuadPart = -(LONGLONG)(w * 10000); SetWaitableTimer(t, &d, 0, nullptr, nullptr, FALSE); WaitForSingleObject(t, 1000); }
        next += per;
        if (!run) break;
        if (S.stall || (cap && S.micStall)) continue;
        if (cap) queued++;
        else {
          S.events++;
          if (i.shared) { fill -= i.period; if (fill < 0) { S.underruns++; fill = 0; } }
        }
        SetEvent(ev);
      }
      CloseHandle(t);
    });
    return S_OK;
  }
  HRESULT stop() override { run = false; if (th.joinable()) th.join(); return S_OK; }
  HRESULT reset() override { queued = 0; fill = 0; return S_OK; }
  HRESULT getBuffer(uint32_t, uint8_t** p) override { *p = buf.data(); return S.bufferHr; }
  HRESULT releaseBuffer(uint32_t n, bool silent) override {
    fill += n;
    int32_t v = buf[0] | buf[1] << 8 | buf[2] << 16;
    std::lock_guard g(S.m);
    S.written.push_back({silent ? 0 : v, S.events});
    return S_OK;
  }
  HRESULT padding(uint32_t* n) override { *n = (uint32_t)fill.load(); return S_OK; }
  HRESULT clock(double*, int64_t*) override { return E_NOTIMPL; }
  HRESULT nextPacket(const int16_t** p, uint32_t* n, bool* s) override {
    if (queued <= 0) return S_FALSE;
    queued--;
    for (auto& x : pkt) x = counter = (int16_t)(counter == 32767 ? 1 : counter + 1);
    *p = pkt.data(); *n = (uint32_t)pkt.size(); *s = false;
    return S_OK;
  }
  HRESULT releasePacket(uint32_t) override { return S_OK; }
};

struct SimBackend final : IBackend {
  HRESULT open(bool cap, uint32_t rate, uint32_t n, std::unique_ptr<IDeviceStream>& out, OpenError&) override {
    if (FAILED(S.openHr)) return S.openHr;
    if ((cap ? S.capture : S.render) != EpState::Active) return AUDCLNT_E_DEVICE_INVALIDATED;
    out = std::make_unique<SimStream>(cap, rate, n);
    return S_OK;
  }
};
struct SimPlatform final : IPlatform {
  Devices discover(const Config&) override {
    Devices d;
    d.render = {L"r", L"Sim out", S.render}; d.capture = {L"c", L"Sim mic", S.capture}; d.minPeriod = 30000;
    return d;
  }
  std::unique_ptr<IBackend> makeBackend(const Devices&, const Config&) override { return std::make_unique<SimBackend>(); }
  std::shared_ptr<void> watch(std::function<void(bool)> f) override {
    std::lock_guard g(S.m);
    S.changed = std::move(f);
    return std::shared_ptr<void>(this, [](void*) { std::lock_guard g2(S.m); S.changed = nullptr; });
  }
};

// ---- host ----
static struct Host {
  IASIO* a = nullptr;
  ASIOBufferInfo b[3]{};
  int nb = 0, n = 144;
  std::atomic<int> calls{0}, resets{0}, latencyMsgs{0};
  std::atomic<int> readyMode{1};  // 0 never, 1 always
  std::atomic<bool> releaseInCallback{false}, releaseInReset{false};
  std::atomic<int64_t> evAt[20000];
  std::atomic<int> micBreaks{0};
  int32_t micLast = 0;
} H;

static void onSwitch(ASIOInt32 h, ASIOBool) {
  const int k = H.calls;
  if (k < 20000) H.evAt[k] = S.events.load();
  for (int c = 0; c < H.nb; c++) {
    auto* d = (int32_t*)H.b[c].buffers[h];
    for (int i = 0; i < H.n; i++) {
      if (!H.b[c].isInput) { d[i] = (1000 + k) << 8; continue; }
      const int32_t v = d[i] / 65536;
      if (v == 0 ? H.micLast != 0 : v != (H.micLast == 32767 ? 1 : H.micLast + 1)) H.micBreaks++;  // a run of silence counts once
      H.micLast = v;
    }
  }
  H.calls++;
  if (H.releaseInCallback.exchange(false)) { H.a->Release(); return; }
  if (H.readyMode) H.a->outputReady();
}
static void onRate(ASIOSampleRate) {}
static ASIOInt32 onMessage(ASIOInt32 s, ASIOInt32 v, void*, double*) {
  if (s == kAsioSelectorSupported) return v == kAsioResetRequest || v == kAsioLatenciesChanged;
  if (s == kAsioLatenciesChanged) H.latencyMsgs++;
  if (s == kAsioResetRequest) {
    if (H.releaseInReset.exchange(false)) { H.a->stop(); H.a->disposeBuffers(); H.a->Release(); }
    H.resets++;
  }
  return 1;
}
static ASIOCallbacks g_cb = {onSwitch, onRate, onMessage, nullptr};

static ASIOError create(int ins = 0) {
  H.nb = 0;
  if (ins) H.b[H.nb++] = {ASIOTrue, 0, {}};
  H.b[H.nb++] = {ASIOFalse, 0, {}};
  H.b[H.nb++] = {ASIOFalse, 1, {}};
  const ASIOError e = H.a->createBuffers(H.b, H.nb, H.n, &g_cb);
  if (e == ASE_OK) for (int i = 0; i < H.n; i++) ((int32_t*)H.b[H.nb - 2].buffers[1])[i] = 777 << 8;
  return e;
}
static ASIOError start() {
  H.calls = 0; H.micBreaks = 0; H.micLast = 0;
  { std::lock_guard g(S.m); S.written.clear(); }
  return H.a->start();
}
static std::string err() { char b[124]; H.a->getErrorMessage(b); return b; }
static void fresh() {
  H.a = new Btd700Asio(std::make_shared<SimPlatform>());
  H.a->init(nullptr); H.resets = 0; H.latencyMsgs = 0; H.readyMode = 1;
}
// Share of host blocks that reached the device `delay` events after their switch.
static double onTime(int delay, int& found) {
  std::lock_guard g(S.m);
  int ok = 0; found = 0;
  for (auto& w : S.written) {
    const int k = w.v - 1000;
    if (k < 0 || k >= H.calls) continue;
    found++;
    if (w.ev == H.evAt[k] + delay) ok++;
  }
  return found ? (double)ok / found : 0;
}
static bool consecutive() {  // host blocks appear once each, in order
  std::lock_guard g(S.m);
  int last = -1;
  for (auto& w : S.written) { const int k = w.v - 1000; if (k < 0) continue; if (last >= 0 && k != last + 1) return false; last = k; }
  return last > 0;
}

static void pureTests() {
  printf("conversion, FIFO, sizes\n");
  check(toPcm24(INT32_MAX) == 8388607 && toPcm24(INT32_MIN) == -8388608 && toPcm24(0) == 0 && toPcm24(127) == 0 && toPcm24(128) == 1, "24 bit rounding and saturation");
  Dither d{1}; bool ok = toPcm16(0, d) == 0; double sum = 0;
  for (int i = 0; i < 100000; i++) { const int v = toPcm16(65536 * 100 + 16384, d); sum += v; ok &= v >= 98 && v <= 102; }
  check(ok && std::fabs(sum / 100000 - 100.25) < 0.02, "16 bit dither keeps the average");
  ok = true;
  for (int i = 0; i < 1000; i++) ok &= toPcm16(INT32_MAX, d) >= 32766 && toPcm16(INT32_MIN, d) <= -32767;
  check(ok, "16 bit saturation");
  int32_t l[2] = {0x11223300, -256}; const int32_t* src[2] = {l, nullptr}; uint8_t o[12]; Dither dd[2]{{1}, {2}};
  writeStereo(o, src, 2, SampleFmt::Pcm24, dd);
  const uint8_t want[12] = {0x33, 0x22, 0x11, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0, 0, 0};
  check(!memcmp(o, want, 12), "packed 24 bit layout, inactive channel silent");

  MicFifo f; f.init(8); int16_t in[6] = {1, 2, 3, 4, 5, 6}; int32_t out[8];
  f.push(in, 6); f.setLevel(4); f.pop(out, 2);
  check(out[0] == 3 * 65536 && out[1] == 4 * 65536 && f.level() == 2, "FIFO drops the oldest");
  f.setLevel(3); f.pop(out, 3); check(out[0] == 0 && out[1] == 5 * 65536 && f.level() == 0, "FIFO prepends silence");
  f.push(in, 1); check(f.pop(out, 3) == 2 && out[1] == 0 && out[2] == 65536, "FIFO underflow reports the missing part");
  f.push(in, 6); f.push(in, 6); check(f.level() == 8, "FIFO overflow keeps the newest");

  Grid g = gridFor(48000, 30000, 0);
  check(g.min == 144 && sizeValid(g, 256) && sizeValid(g, 512) && sizeValid(g, 2048) && !sizeValid(g, 128) && !sizeValid(g, 150), "sizes at 48 kHz");
  check(gridFor(44100, 30000, 0).min == 144 && gridFor(96000, 30000, 0).min == 288 && gridFor(48000, 50000, 0).min == 240, "sizes follow the device minimum");
  check(gridFor(48000, 30000, 100).preferred == 144 && gridFor(48000, 30000, 480).preferred == 480 && gridFor(48000, 0, 5000).preferred == 2048, "preferred size");
}

// ---- host that finishes its blocks on another thread ----
static struct Threaded {
  HANDLE work = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  std::atomic<int> k{0}, half{0}, slowAt{-1}, skipAt{-1};
  std::atomic<double> slowMs{0};
  std::atomic<bool> quit{false};
} T;
static void onSwitchThreaded(ASIOInt32 h, ASIOBool) { T.k = H.calls++; T.half = h; SetEvent(T.work); }
static ASIOCallbacks g_cbT = {onSwitchThreaded, onRate, onMessage, nullptr};

// Runs 0.6 s with one slow block or one missing outputReady call at block 100.
// stale: blocks sent out of order or twice; missing: blocks between the first and the last that never went out.
static bool threadedRun(double slowMs, bool skip, int& stale, int& missing) {
  fresh(); H.a->outputReady();
  H.nb = 2; H.b[0] = {ASIOFalse, 0, {}}; H.b[1] = {ASIOFalse, 1, {}};
  if (H.a->createBuffers(H.b, 2, H.n, &g_cbT) != ASE_OK) { H.a->Release(); return false; }
  T.quit = false; T.slowMs = slowMs; T.slowAt = skip ? -1 : 100; T.skipAt = skip ? 100 : -1;
  ResetEvent(T.work);
  std::thread th([] {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    while (WaitForSingleObject(T.work, INFINITE) == WAIT_OBJECT_0 && !T.quit) {
      const int k = T.k, h = T.half;
      const int64_t t = qpcNow();
      while (qpcMs(qpcNow() - t) < (k == T.slowAt ? T.slowMs.load() : 0.5)) YieldProcessor();
      auto* d = (int32_t*)H.b[0].buffers[h];
      for (int i = 0; i < H.n; i++) d[i] = (1000 + k) << 8;
      if (k != T.skipAt) H.a->outputReady();
    }
  });
  const bool ok = start() == ASE_OK;
  Sleep(600);
  H.a->stop();
  T.quit = true; SetEvent(T.work); th.join();
  int first = -1, last = -1, n = 0;
  stale = 0;
  {
    std::lock_guard g(S.m);
    for (auto& w : S.written) {
      if (w.v < 1000) continue;
      if (last >= 0 && w.v <= last) { stale++; continue; }
      if (first < 0) first = w.v;
      last = w.v; n++;
    }
  }
  missing = last - first + 1 - n;
  H.a->disposeBuffers(); H.a->Release();
  return ok && last > 1150;
}

// A host that obeys every reset request. Returns how many came.
static int obey(double sec, int ins = 0) {
  const int before = H.resets;
  int done = before;
  until(sec, [&] {
    if (H.resets != done) { done = H.resets; H.a->stop(); H.a->disposeBuffers(); if (create(ins) == ASE_OK) start(); }
    return false;
  });
  return H.resets - before;
}

static void recoveryTests() {
  ASIOInt32 a, b;
  char t[120];
  printf("output unplugged after the reset request\n");
  fresh(); create(); start(); Sleep(100);
  S.bufferHr = AUDCLNT_E_DEVICE_INVALIDATED;
  check(until(2, [] { return H.resets == 1; }), "first request while it is listed as active");
  S.render = EpState::Unplugged; S.bufferHr = S_OK; S.notify();
  H.a->stop(); H.a->disposeBuffers();
  check(create() == ASE_NotPresent, "createBuffers fails");
  Sleep(1500); check(H.resets == 1, "no request while it is unplugged");
  S.render = EpState::Active; S.notify();
  check(until(3, [] { return H.resets == 2; }), "second request once it is back");
  check(create() == ASE_OK, "buffers created again");
  S.render = EpState::Unplugged; H.a->setSampleRate(44100);  // closes the streams, so start has to reopen them
  check(start() == ASE_NotPresent, "start fails when it goes away again");
  S.notify(); Sleep(500);
  S.render = EpState::Active; S.notify();
  check(until(3, [] { return H.resets == 3; }), "third request after the failed start");
  check(start() == ASE_OK && until(1, [] { return H.calls > 50; }), "plays again");
  H.a->stop(); H.a->disposeBuffers(); H.a->Release();

  printf("requests are rate-limited\n");
  fresh(); create(); start(); Sleep(100);
  S.openHr = AUDCLNT_E_DEVICE_IN_USE; S.bufferHr = AUDCLNT_E_DEVICE_INVALIDATED;
  int n = obey(8);
  snprintf(t, sizeof t, "active but busy: %d requests in 8 s", n); check(n >= 2 && n <= 5, t);
  S.openHr = S_OK; S.bufferHr = S_OK;
  S.render = EpState::Unplugged; S.notify(); Sleep(500); S.render = EpState::Active; S.notify();
  n = obey(3);
  check(n == 1 && H.calls > 50, "replugging shortens the delay, then it plays");
  H.a->stop(); H.a->disposeBuffers(); H.a->Release();
  fresh(); create(); S.stall = true; start();
  n = obey(8);
  snprintf(t, sizeof t, "opens but never streams: %d requests in 8 s", n); check(n >= 2 && n <= 5, t);
  S.stall = false; H.a->stop(); H.a->disposeBuffers(); H.a->Release();

  printf("start reopens in another mode\n");
  fresh(); H.a->outputReady(); create(); start(); Sleep(100);
  H.a->getLatencies(&a, &b); check(b == 144, "exclusive latency");
  S.bufferHr = AUDCLNT_E_DEVICE_INVALIDATED; until(2, [] { return H.resets >= 1; });
  S.bufferHr = S_OK; S.shared = true;
  H.a->stop(); H.latencyMsgs = 0;
  check(start() == ASE_OK, "start");
  H.a->getLatencies(&a, &b); check(b == 480 + 144, "shared latency reported");
  check(until(1, [] { return H.latencyMsgs >= 1; }), "host told about the change");
  H.a->stop(); H.a->disposeBuffers(); H.a->Release(); S.shared = false;
}

static void readyTests() {
  ASIOInt32 a, b;
  char t[120];
  printf("first outputReady after getLatencies\n");
  fresh(); create(); H.a->getLatencies(&a, &b); check(b == 288, "2N before");
  H.a->outputReady(); start(); Sleep(300);
  H.a->getLatencies(&a, &b); check(b == 144 && H.latencyMsgs == 1, "N while running, host told exactly once");
  H.a->stop(); H.a->disposeBuffers(); H.a->Release();

  printf("host that finishes blocks on another thread\n");
  int stale = 0, missing = 0;
  bool ok = threadedRun(4, false, stale, missing);
  snprintf(t, sizeof t, "one 4 ms block: %d stale, %d lost", stale, missing); check(ok && stale == 0 && missing == 1, t);
  ok = threadedRun(5, false, stale, missing);  // the next block may miss its own deadline too
  snprintf(t, sizeof t, "one 5 ms block: %d stale, %d lost", stale, missing); check(ok && stale == 0 && missing <= 2, t);
  ok = threadedRun(8, false, stale, missing);
  snprintf(t, sizeof t, "one 8 ms block: %d stale, %d lost", stale, missing); check(ok && stale == 0 && missing <= 4, t);
  ok = threadedRun(0, true, stale, missing);
  snprintf(t, sizeof t, "one outputReady call left out: %d stale, %d lost", stale, missing); check(ok && stale == 0 && missing <= 4, t);
}

static void raceTest() {
  printf("calls from a second thread while buffers come and go\n");
  fresh();
  std::atomic<bool> quit{false};
  std::thread th([&] {
    while (!quit) {
      ASIOChannelInfo i{}; i.channel = 0; i.isInput = ASIOFalse;
      H.a->getChannelInfo(&i);
      H.a->setSampleRate(48000);
      H.a->stop();
    }
  });
  bool ok = true;
  for (int i = 0; i < 100; i++) { ok &= create() == ASE_OK; start(); Sleep(i % 8); H.a->disposeBuffers(); }
  quit = true; th.join();
  check(ok, "100 cycles");
  ASIOChannelInfo i{}; i.channel = 1; i.isInput = ASIOFalse;
  create(); H.a->getChannelInfo(&i); check(i.isActive == ASIOTrue, "channel active with buffers");
  H.a->disposeBuffers(); H.a->getChannelInfo(&i); check(i.isActive == ASIOFalse, "and inactive without");
  H.a->Release();
}

// EnableMic must be on.
static void micLossTests() {
  printf("microphone that stops or never starts\n");
  S.micStall = true;
  fresh(); create(1); start();
  int n = obey(4, 1);
  check(n == 0 && err().find("microphone delivers no data") != std::string::npos, "never delivered: error text, no request");
  { const int c = H.calls; Sleep(100); check(H.calls > c + 20, "output keeps running"); }
  H.micLast = 0; S.micStall = false;
  check(until(1, [] { return H.micLast != 0; }) && H.resets == 0, "a late start is picked up without a reset");
  H.a->stop(); H.a->disposeBuffers(); H.a->Release();

  fresh(); create(1); start(); Sleep(1000); S.micStall = true;
  check(until(3, [] { return H.resets == 1; }), "delivered, then stopped: one request");
  H.a->stop(); H.a->disposeBuffers(); S.micStall = false; create(1); start(); Sleep(1000);
  S.micStall = true; Sleep(3000);
  check(H.resets == 1, "no second request after a short run");
  S.micStall = false; Sleep(10500); S.micStall = true;
  check(until(3, [] { return H.resets == 2; }), "another one after 10 s of stable data");
  S.micStall = false; H.a->stop(); H.a->disposeBuffers(); H.a->Release();
}

int main() {
  setvbuf(stdout, nullptr, _IONBF, 0);
  wchar_t tmp[MAX_PATH]; GetModuleFileNameW(nullptr, tmp, MAX_PATH);
  std::wstring dir = tmp; dir = dir.substr(0, dir.find_last_of(L'\\')) + L"\\unitdata";
  CreateDirectoryW(dir.c_str(), nullptr);
  SetEnvironmentVariableW(L"BTD700ASIO_DATA_DIR", dir.c_str());
  auto setMic = [&](bool on) { saveConfigValue(L"EnableMic", on ? L"1" : L"0"); };
  setMic(false);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  pureTests();
  int found; ASIOInt32 a, b;

  printf("host with outputReady\n");
  fresh(); H.a->outputReady();
  check(create() == ASE_OK && start() == ASE_OK, "start");
  Sleep(600); H.a->stop();
  double r = onTime(0, found);
  printf("       %d blocks, %.1f%% written in their own event\n", found, r * 100);
  check(found > 150 && r > 0.97 && consecutive(), "each block goes out in the event that asked for it");
  { bool pre = false; std::lock_guard g(S.m); for (size_t i = 1; i < S.written.size(); i++) if (S.written[i].v == 1000) pre = S.written[i - 1].v == 777; check(pre, "buffer half 1 filled before start goes out first"); }
  H.a->getLatencies(&a, &b); check(a == 0 && b == 144, "latency N");
  H.a->disposeBuffers(); H.a->Release();

  printf("host without outputReady\n");
  fresh(); H.readyMode = 0;
  create(); H.a->getLatencies(&a, &b); check(b == 288, "latency 2N");
  start(); Sleep(400); H.a->stop();
  r = onTime(1, found);
  printf("       %d blocks, %.1f%% written one event later\n", found, r * 100);
  check(found > 90 && r > 0.95 && consecutive(), "each block goes out one event later, none lost");

  printf("host that stops and resumes calling outputReady\n");
  H.a->outputReady(); H.readyMode = 1; start(); Sleep(100); H.latencyMsgs = 0; H.readyMode = 0;
  check(until(1, [] { return H.latencyMsgs >= 1; }), "latency change reported");
  H.a->getLatencies(&a, &b); check(b == 288, "falls back to 2N");
  H.readyMode = 1; H.latencyMsgs = 0;
  check(until(2, [] { return H.latencyMsgs >= 1; }), "change reported again");
  H.a->getLatencies(&a, &b); check(b == 144, "returns to N");
  H.a->stop(); H.a->disposeBuffers(); H.a->Release();

  printf("output disabled while playing\n");
  fresh(); create(); start(); Sleep(100);
  S.render = EpState::Disabled; S.stall = true; S.notify();
  const ULONGLONG t0 = GetTickCount64();
  check(until(3, [] { return H.resets >= 1; }), "reset requested");
  printf("       after %llu ms: %s\n", GetTickCount64() - t0, err().c_str());
  check(err().find("disabled in Windows") != std::string::npos, "message says disabled");
  const int c0 = H.calls; Sleep(50); check(H.calls == c0 && S.renderOpen == 0, "no more callbacks, device released");
  check(H.a->stop() == ASE_OK && H.a->disposeBuffers() == ASE_OK, "stop and dispose after the loss");
  check(create() == ASE_NotPresent && err().find("disabled") != std::string::npos, "createBuffers refused with the reason");
  check(create() == ASE_NotPresent, "and again");
  Sleep(1500); check(H.resets == 1, "no repeated requests while it stays disabled");
  S.render = EpState::Active; S.stall = false; S.notify();
  check(until(3, [] { return H.resets >= 2; }), "second request once it is back");
  check(create() == ASE_OK && start() == ASE_OK && until(1, [] { return H.calls > 50; }), "plays again");

  printf("invalidated while still listed as active\n");
  H.resets = 0; S.bufferHr = AUDCLNT_E_DEVICE_INVALIDATED;
  check(until(2, [] { return H.resets == 1; }), "reset requested, at most a second after the previous one");
  S.bufferHr = S_OK; H.a->stop();
  check(start() == ASE_OK && until(1, [] { return H.calls > 50; }), "a plain start reopens the device");
  H.a->stop(); H.a->disposeBuffers();

  printf("output in use\n");
  S.openHr = AUDCLNT_E_DEVICE_IN_USE;
  check(create() == ASE_NotPresent && err().find("in use by another app") != std::string::npos, "clear message");
  S.openHr = S_OK; check(create() == ASE_OK, "works afterwards");

  printf("releases at awkward moments\n");
  start(); Sleep(80); H.releaseInCallback = true;
  check(until(2, [] { return S.renderOpen == 0 && g_objects == 0; }), "released inside bufferSwitch");
  { const int c = H.calls; Sleep(50); check(H.calls == c, "no callback afterwards"); }
  fresh(); create(); start(); Sleep(80); H.releaseInReset = true; S.bufferHr = AUDCLNT_E_DEVICE_INVALIDATED;
  check(until(3, [] { return H.resets == 1 && g_objects == 0; }), "released inside the reset request");
  S.bufferHr = S_OK; Sleep(50);

  printf("microphone\n");
  fresh();
  H.a->getChannels(&a, &b); check(a == 0 && b == 2, "off by default");
  create(); start(); Sleep(100); setMic(true);
  check(until(3, [] { return H.resets >= 1; }), "switching it on asks for a reset");
  H.a->stop(); H.a->disposeBuffers();
  H.a->getChannels(&a, &b); check(a == 1 && b == 2, "then one input");
  check(create(0) == ASE_OK && start() == ASE_OK && S.captureOpen == 0, "not opened while the host uses only outputs");
  Sleep(60); H.a->stop(); H.a->disposeBuffers();
  for (auto [phase, jit] : {std::pair{1.5, 0.0}, {0.2, 0.0}, {2.9, 0.0}, {0.2, 0.4}, {2.9, -0.3}}) {
    S.micPhaseMs = phase; S.micJitterMs = jit;
    create(1); start(); Sleep(900);
    const int brk = H.micBreaks, n = H.calls;
    H.a->stop(); H.a->disposeBuffers();
    char t[100]; snprintf(t, sizeof t, "phase %.1f ms, jitter %.1f ms: %d calls, %d discontinuities", phase, jit, n, brk);
    check(n > 200 && brk <= 6, t);  // at most the start, one silence insertion and one correction
  }
  S.micPhaseMs = 1.5; S.micJitterMs = 0;
  H.resets = 0; create(1); start(); Sleep(200); S.micStall = true;
  check(until(3, [] { return H.resets == 1; }), "mic loss asks for a reset");
  { const int c = H.calls; Sleep(100); check(H.calls > c + 20, "output keeps running"); }
  S.micStall = false; H.a->stop(); H.a->disposeBuffers(); setMic(false);
  Sleep(400);

  printf("shared-mode fallback\n");
  S.shared = true;
  for (int n : {144, 480, 512}) {
    H.n = n; S.underruns = 0; create(); H.a->getLatencies(&a, &b); start(); Sleep(600); H.a->stop(); H.a->disposeBuffers();
    char t[100]; snprintf(t, sizeof t, "%d samples: %d calls, %d underruns, latency %ld", n, H.calls.load(), S.underruns.load(), (long)b);
    check(H.calls > 450 * 48 / n && S.underruns == 0 && consecutive() && b == 480 + n, t);
  }
  H.a->Release();
  S.shared = false; H.n = 144;

  recoveryTests();
  readyTests();
  raceTest();
  setMic(true); micLossTests(); setMic(false);
  check(until(1, [] { return g_objects == 0; }), "all objects released");
  printf("%d passed, %d failed\n", g_ok, g_fail);
  return g_fail ? 1 : 0;
}
