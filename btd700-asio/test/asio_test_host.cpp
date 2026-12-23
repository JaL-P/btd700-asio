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

// Minimal ASIO host for checking the driver against the real BTD 700.
// Plays at -40 dBFS by default and never louder than 0.05. Its settings live next to the program
// (testdata\), so the user's driver settings are not touched.
#include <windows.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>
#include "asio_sdk.h"
#include "guids.h"
#include "shared.h"

static struct Opt {
  std::wstring dll;
  bool registered = false, silent = false, in = false, noReady = false, threaded = false, seq = false, panel = false;
  bool userConfig = false, shared = false, inOnly = false;
  int frames = 0, rate = 48000, load = 0;
  double seconds = 5, amp = 0.01;
} o;

static int g_failed = 0, g_passed = 0;
static bool check(bool ok, const char* what) {
  printf("  [%s] %s\n", ok ? "ok" : "FAIL", what);
  ok ? g_passed++ : g_failed++;
  return ok;
}

// ---- loading ----
static std::wstring exeDir() {
  wchar_t b[MAX_PATH];
  GetModuleFileNameW(nullptr, b, MAX_PATH);
  std::wstring s = b;
  return s.substr(0, s.find_last_of(L'\\'));
}
static IASIO* load() {
  void* p = nullptr;
  HRESULT hr;
  if (o.registered) {
    hr = CoCreateInstance(CLSID_Btd700Asio, nullptr, CLSCTX_INPROC_SERVER, CLSID_Btd700Asio, &p);
  } else {
    static HMODULE m = LoadLibraryW(o.dll.c_str());
    if (!m) { printf("LoadLibrary failed: %lu\n", GetLastError()); return nullptr; }
    using Get = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
    static auto get = (Get)(void*)GetProcAddress(m, "DllGetClassObject");
    if (!get) { printf("the DLL has no DllGetClassObject\n"); return nullptr; }
    IClassFactory* f = nullptr;
    hr = get(CLSID_Btd700Asio, IID_IClassFactory, (void**)&f);
    if (SUCCEEDED(hr)) { hr = f->CreateInstance(nullptr, CLSID_Btd700Asio, &p); f->Release(); }
  }
  if (FAILED(hr)) printf("creating the driver failed: 0x%08X\n", (unsigned)hr);
  return (IASIO*)p;
}
static std::string errorOf(IASIO* a) { char b[124] = ""; a->getErrorMessage(b); return b; }

// ---- host state ----
static struct Host {
  IASIO* a = nullptr;
  ASIOBufferInfo b[4]{};
  int nb = 0, frames = 0;
  std::atomic<uint64_t> calls{0}, orderErrors{0}, posErrors{0}, afterStop{0};
  std::atomic<bool> expectCalls{false}, stopInside{false}, reset{false}, getters{false};
  std::atomic<int> latencyMsgs{0}, overloadMsgs{0}, resetMsgs{0};
  int lastHalf = 1;
  int64_t lastPos = -1, pos0 = 0, posN = 0, t0 = 0, tN = 0, prevT = 0;
  std::vector<float> iv;
  double phase = 0, peakIn = 0;
  HANDLE work = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  std::atomic<int> workHalf{0};
  std::atomic<bool> quit{false};
  void clear() {
    calls = orderErrors = posErrors = afterStop = 0;
    latencyMsgs = overloadMsgs = resetMsgs = 0;
    lastHalf = 1; lastPos = -1; prevT = 0; iv.clear(); iv.reserve(200000); peakIn = 0; reset = false;
  }
} H;

static void spinMs(double ms) { const int64_t t = qpcNow(); while (qpcMs(qpcNow() - t) < ms) YieldProcessor(); }

static void render(int half) {
  for (int k = 0; k < H.nb; k++) {
    auto* d = (int32_t*)H.b[k].buffers[half];
    if (H.b[k].isInput) {
      for (int i = 0; i < H.frames; i++) H.peakIn = std::max(H.peakIn, std::fabs(d[i] / 2147483648.0));
      continue;
    }
    for (int i = 0; i < H.frames; i++)
      d[i] = o.silent ? 0 : (int32_t)(o.amp * 2147483647.0 * sin(H.phase + 2 * 3.14159265358979 * 440 * i / o.rate));
  }
  H.phase = fmod(H.phase + 2 * 3.14159265358979 * 440 * H.frames / o.rate, 2 * 3.14159265358979);
  if (o.load) spinMs(o.load * 10.0 * H.frames / o.rate);
}

static ASIOTime* onSwitchTime(ASIOTime* t, ASIOInt32 half, ASIOBool) {
  const int64_t now = qpcNow();
  if (!H.expectCalls) H.afterStop++;
  if (half == H.lastHalf) H.orderErrors++;
  H.lastHalf = half;
  if (t && (t->timeInfo.flags & kSamplePositionValid)) {
    const int64_t p = ((int64_t)t->timeInfo.samplePosition.hi << 32) | t->timeInfo.samplePosition.lo;
    if (p != H.lastPos + (H.lastPos < 0 ? 1 : H.frames)) H.posErrors++;
    H.lastPos = p;
    if (H.calls == 0) { H.pos0 = p; H.t0 = now; }
    H.posN = p; H.tN = now;
  }
  if (H.prevT && H.iv.size() < H.iv.capacity()) H.iv.push_back((float)qpcMs(now - H.prevT));
  H.prevT = now;
  H.calls++;
  if (H.getters) {
    ASIOInt32 x, y; ASIOSampleRate r; ASIOSamples s; ASIOTimeStamp ts; ASIOChannelInfo ci{};
    H.a->getLatencies(&x, &y); H.a->getSampleRate(&r); H.a->getSamplePosition(&s, &ts); H.a->getChannels(&x, &y); H.a->getChannelInfo(&ci);
  }
  if (o.threaded) { H.workHalf = half; SetEvent(H.work); }
  else { render(half); if (!o.noReady) H.a->outputReady(); }
  if (H.stopInside.exchange(false)) { H.a->stop(); H.expectCalls = false; }
  return nullptr;
}
static void onSwitch(ASIOInt32 half, ASIOBool d) { onSwitchTime(nullptr, half, d); }
static void onRate(ASIOSampleRate) {}
static ASIOInt32 onMessage(ASIOInt32 sel, ASIOInt32 value, void*, double*) {
  switch (sel) {
    case kAsioSelectorSupported:
      return value == kAsioResetRequest || value == kAsioLatenciesChanged || value == kAsioOverload || value == kAsioSupportsTimeInfo ||
             value == kAsioEngineVersion;
    case kAsioEngineVersion: return 2;
    case kAsioSupportsTimeInfo: return 1;
    case kAsioResetRequest: H.resetMsgs++; H.reset = true; return 1;
    case kAsioLatenciesChanged: H.latencyMsgs++; return 1;
    case kAsioOverload: H.overloadMsgs++; return 1;
  }
  return 0;
}
static ASIOCallbacks g_cb = {onSwitch, onRate, onMessage, onSwitchTime};

static void pump(double sec, const std::function<bool()>& stop = {}) {  // waits like a program with a window
  const ULONGLONG end = GetTickCount64() + (ULONGLONG)(sec * 1000);
  for (;;) {
    const ULONGLONG n = GetTickCount64();
    if (n >= end || (stop && stop())) return;
    MsgWaitForMultipleObjects(0, nullptr, FALSE, (DWORD)std::min<ULONGLONG>(end - n, 50), QS_ALLINPUT);
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
  }
}

static ASIOError create(int frames, int ins, int outs = 2) {
  ASIOBufferInfo b[4]{};
  int n = 0;
  for (int i = 0; i < ins; i++) b[n++] = {ASIOTrue, i, {}};
  for (int i = 0; i < outs; i++) b[n++] = {ASIOFalse, i, {}};
  const ASIOError e = H.a->createBuffers(b, n, frames, &g_cb);
  if (e != ASE_OK) {  // existing buffers stay valid
    printf("  createBuffers(%d, %d in, %d out): error %ld '%s'\n", frames, ins, outs, (long)e, errorOf(H.a).c_str());
    return e;
  }
  std::copy(b, b + n, H.b);
  H.nb = n;
  H.frames = frames;
  return e;
}
static ASIOError start() {
  H.clear();
  for (int k = 0; k < H.nb; k++) if (!H.b[k].isInput) memset(H.b[k].buffers[1], 0, H.frames * 4);
  H.expectCalls = true;
  const ASIOError e = H.a->start();
  if (e != ASE_OK) { H.expectCalls = false; printf("  start: error %ld '%s'\n", (long)e, errorOf(H.a).c_str()); }
  return e;
}
static ASIOError stop() { const ASIOError e = H.a->stop(); H.expectCalls = false; return e; }

static std::string lastSummary() {
  std::ifstream f(exeDir() + L"\\testdata\\logs\\btd700asio.log");
  std::string l, r;
  while (std::getline(f, l)) if (l.find("SUMMARY") != std::string::npos) r = l.substr(l.find("SUMMARY"));
  return r;
}
static float pct(std::vector<float> v, double q) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[std::min(v.size() - 1, (size_t)(q * v.size()))];
}

static int playTest() {
  ASIOInt32 in, out, mn, mx, pref, gran, li, lo;
  if (H.a->init(GetDesktopWindow()) != ASIOTrue) { printf("init failed: %s\n", errorOf(H.a).c_str()); return 2; }
  if (H.a->setSampleRate(o.rate) != ASE_OK) { printf("rate %d refused: %s\n", o.rate, errorOf(H.a).c_str()); return 2; }
  H.a->getChannels(&in, &out);
  H.a->getBufferSize(&mn, &mx, &pref, &gran);
  printf("inputs %ld, outputs %ld, buffer min %ld max %ld preferred %ld step %ld\n", (long)in, (long)out, (long)mn, (long)mx, (long)pref, (long)gran);
  if (o.panel) { H.a->controlPanel(); return 0; }
  const int n = o.frames ? o.frames : pref;
  if (!o.noReady) H.a->outputReady();
  if (create(n, o.in ? 1 : 0, o.inOnly ? 0 : 2) != ASE_OK) return 2;
  H.a->getLatencies(&li, &lo);
  std::thread worker;
  if (o.threaded) worker = std::thread([] {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    while (WaitForSingleObject(H.work, INFINITE) == WAIT_OBJECT_0 && !H.quit) { render(H.workHalf); if (!o.noReady) H.a->outputReady(); }
  });
  int rc = 0;
  if (start() != ASE_OK) rc = 2;
  else {
    pump(o.seconds, [] { return H.reset.load(); });
    const bool reset = H.reset;
    stop();
    pump(0.1);
    const double sec = qpcMs(H.tN - H.t0) / 1000;
    const double hz = sec > 0 ? (double)(H.posN - H.pos0) / sec : 0;
    printf("callbacks %llu in %.2f s, buffer %d (%.2f ms), measured rate %.1f Hz\n", H.calls.load(), sec, n, 1000.0 * n / o.rate, hz);
    printf("callback interval ms: p50 %.3f p99 %.3f max %.3f\n", pct(H.iv, .5), pct(H.iv, .99), pct(H.iv, 1));
    printf("latency (PC side only, Bluetooth not included): in %ld, out %ld samples (%.2f ms)\n", (long)li, (long)lo, 1000.0 * lo / o.rate);
    printf("order errors %llu, position errors %llu, callbacks after stop %llu, overload msgs %d, latency msgs %d, reset msgs %d\n",
           H.orderErrors.load(), H.posErrors.load(), H.afterStop.load(), H.overloadMsgs.load(), H.latencyMsgs.load(), H.resetMsgs.load());
    if (o.in) printf("mic peak %.8f (%s)\n", H.peakIn, H.peakIn > 0 ? "signal present" : "digital silence");
    if (reset) printf("the driver asked for a reset: %s\n", errorOf(H.a).c_str());
    printf("driver: %s\n", lastSummary().c_str());
    const std::string s = lastSummary();
    const bool clean = s.find(" late=0 missed=0 hostLate=0 hostOverrun=0 micUnder=0 micOver=0 writeErr=0") != std::string::npos;
    printf("result: %s\n", clean && !reset && !H.orderErrors && !H.posErrors && !H.afterStop && H.calls ? "CLEAN" : "NOT CLEAN");
    if (!o.shared && s.find("shared=1") != std::string::npos)
      printf("WARNING: Windows refused exclusive mode, so this ran in slower shared mode and says nothing about the 3 ms mode\n");
    if (!clean || reset) rc = 1;
  }
  H.a->disposeBuffers();
  H.quit = true;
  SetEvent(H.work);
  if (worker.joinable()) worker.join();
  return rc;
}

static bool runFor(double s) {  // start, run, stop; true if callbacks came at about the right number
  if (start() != ASE_OK) return false;
  pump(s);
  stop();
  const double want = s * o.rate / H.frames - 4;  // at least four start-up events stay silent and do not reach the host
  const bool ok = H.calls > want * 0.8 && H.calls < want * 1.1 && !H.orderErrors && !H.posErrors;
  if (!ok) printf("  %llu callbacks, about %.0f expected, %llu order and %llu position errors\n", H.calls.load(), want, H.orderErrors.load(), H.posErrors.load());
  pump(0.03);
  return ok && !H.afterStop;
}
static void onThread(const std::function<void()>& f) { std::thread(f).join(); }
static DWORD handles() { DWORD n = 0; GetProcessHandleCount(GetCurrentProcess(), &n); return n; }

static int sequenceTest() {
  ASIOInt32 a, b, c, d;
  ASIOSampleRate r;
  IASIO* x = H.a;
  o.silent = true;
  printf("1. before init\n");
  check(x->getChannels(&a, &b) == ASE_NotPresent, "getChannels before init is refused");
  check(x->start() == ASE_NotPresent, "start before init is refused");
  void* p = nullptr;
  check(x->QueryInterface(IID_IUnknown, &p) == S_OK && p, "IUnknown"); if (p) ((IUnknown*)p)->Release();
  check(x->QueryInterface(IID_IClassFactory, &p) == E_NOINTERFACE, "unknown interface refused");
  { IASIO* y = load(); check(y && y->Release() == 0, "second instance created and released without init"); }
  if (!check(x->init(GetDesktopWindow()) == ASIOTrue, "init")) { printf("  %s\n", errorOf(x).c_str()); return 2; }

  printf("2. queries without buffers\n");
  check(x->getChannels(&a, &b) == ASE_OK && a == 0 && b == 2, "0 inputs and 2 outputs by default");
  ASIOChannelInfo ci{}; ci.isInput = ASIOTrue;
  check(x->getChannelInfo(&ci) == ASE_InvalidParameter, "no input channel to describe");
  ci.isInput = ASIOFalse;
  check(x->getChannelInfo(&ci) == ASE_OK && ci.type == ASIOSTInt32LSB && !ci.isActive, "output channel info");
  check(x->getBufferSize(&a, &b, &c, &d) == ASE_OK && a == 144 && c == 144 && b == 2048 && d == 16, "sizes 144 to 2048, preferred 144");
  check(x->getLatencies(&a, &b) == ASE_OK && a == 0 && b > 0, "latencies: input 0");
  check(x->canSampleRate(44100) == ASE_OK && x->canSampleRate(96000) == ASE_OK && x->canSampleRate(88200) == ASE_NoClock, "rates");
  ASIOClockSource cs[2]; a = 2;
  check(x->getClockSources(cs, &a) == ASE_OK && a == 1 && x->setClockSource(0) == ASE_OK, "one clock");
  ASIOSamples sp; ASIOTimeStamp ts;
  check(x->getSamplePosition(&sp, &ts) == ASE_SPNotAdvancing, "no position while stopped");
  check(x->start() == ASE_InvalidMode && x->stop() == ASE_InvalidMode && x->disposeBuffers() == ASE_OK, "start and stop without buffers refused, dispose harmless");
  check(x->outputReady() == ASE_OK, "outputReady supported");

  printf("3. refused requests leave the driver usable\n");
  check(create(128, 0) == ASE_InvalidMode && errorOf(x).find("too small") != std::string::npos, "128 refused with a clear message");
  check(create(150, 0) == ASE_InvalidMode, "size off the grid refused");
  check(create(144, 1) == ASE_InvalidParameter, "input refused while the mic is off");
  check(create(144, 0, 3) == ASE_InvalidParameter, "third output refused");
  check(create(144, 0) == ASE_OK, "144 accepted right after");
  check(create(144, 0) == ASE_InvalidMode, "second createBuffers refused");
  check(x->getLatencies(&a, &b) == ASE_OK && a == 0 && b == 144, "output latency 144 with outputReady");
  check(runFor(0.5), "144 runs");
  check(x->disposeBuffers() == ASE_OK && x->disposeBuffers() == ASE_OK, "dispose twice");

  printf("4. sizes, restarts, buffers created but not started\n");
  for (int n : {144, 256, 512, 2048}) {
    char t[64]; snprintf(t, sizeof t, "%d: run, run again, dispose", n);
    const bool ok = create(n, 0) == ASE_OK && runFor(0.6) && runFor(0.6);
    check((x->disposeBuffers() == ASE_OK) && ok, t);
  }
  check(create(144, 0) == ASE_OK && x->disposeBuffers() == ASE_OK, "create and dispose without start");
  check(create(144, 0, 1) == ASE_OK && runFor(0.3) && x->disposeBuffers() == ASE_OK, "one output only");

  printf("5. calls from different threads\n");
  ASIOError e1 = -1, e2 = -1, e3 = -1, e4 = -1;
  onThread([&] { e1 = create(144, 0); });
  onThread([&] { CoInitializeEx(nullptr, COINIT_MULTITHREADED); e2 = start(); CoUninitialize(); });
  pump(0.4);
  onThread([&] { e3 = stop(); });
  const uint64_t n5 = H.calls;
  onThread([&] { CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); e4 = x->disposeBuffers(); CoUninitialize(); });
  check(!e1 && !e2 && !e3 && !e4 && n5 > 80, "create, start, stop and dispose on four threads");
  {
    std::atomic<bool> q{false};
    H.getters = true;
    std::thread g([&] {
      ASIOInt32 i, j, k, l; ASIOSampleRate sr; ASIOSamples s; ASIOTimeStamp t; ASIOChannelInfo info{};
      while (!q) { x->getChannels(&i, &j); x->getLatencies(&i, &j); x->getBufferSize(&i, &j, &k, &l); x->getSampleRate(&sr); x->getSamplePosition(&s, &t); x->getChannelInfo(&info); Sleep(0); }
    });
    bool ok = true;
    for (int i = 0; i < 4; i++) ok &= create(144, 0) == ASE_OK && runFor(0.3) && x->disposeBuffers() == ASE_OK;
    q = true; g.join(); H.getters = false;
    check(ok, "queries from the callback and another thread during start, stop and dispose");
  }

  printf("6. stop from inside the callback\n");
  check(create(144, 0) == ASE_OK && start() == ASE_OK, "running");
  pump(0.2); H.stopInside = true; pump(0.2);
  { const uint64_t n = H.calls; pump(0.1); check(H.calls == n && !H.afterStop, "no callback after it"); }
  check(x->stop() == ASE_OK && runFor(0.3), "starts again");

  printf("7. sample rate changes\n");
  check(x->setSampleRate(44100) == ASE_OK && x->getSampleRate(&r) == ASE_OK && r == 44100, "44.1 kHz with idle buffers");
  o.rate = 44100;
  check(runFor(0.5), "runs at 44.1 kHz");
  check(start() == ASE_OK && x->setSampleRate(48000) == ASE_OK, "48 kHz asked for while running");
  pump(1.0, [] { return H.reset.load(); });
  check(H.reset && x->getSampleRate(&r) == ASE_OK && r == 44100, "reset requested, old rate kept meanwhile");
  stop(); x->disposeBuffers(); o.rate = 48000;
  check(x->getSampleRate(&r) == ASE_OK && r == 48000 && create(144, 0) == ASE_OK && runFor(0.3), "48 kHz after the reset");
  x->disposeBuffers();
  check(x->setSampleRate(96000) == ASE_OK && create(144, 0) == ASE_InvalidMode, "144 refused at 96 kHz");
  o.rate = 96000;
  check(create(288, 0) == ASE_OK && runFor(0.5) && x->disposeBuffers() == ASE_OK, "288 runs at 96 kHz");
  o.rate = 48000; x->setSampleRate(48000);

  printf("8. host that never calls outputReady\n");
  {
    IASIO* y = load(); H.a = y;
    o.noReady = true;
    check(y && y->init(nullptr) == ASIOTrue && create(144, 0) == ASE_OK, "new instance");
    check(y->getLatencies(&a, &b) == ASE_OK && b == 288, "output latency 288");
    check(runFor(0.5), "runs");
    o.noReady = false;
    check(start() == ASE_OK, "running");
    pump(0.1);
    y->Release();  // released while running
    H.expectCalls = false; pump(0.1);
    check(!H.afterStop, "released while running, no callback afterwards");
    H.a = x;
  }

  printf("9. output busy\n");
  {
    check(create(144, 0) == ASE_OK && start() == ASE_OK, "first instance running");
    IASIO* y = load();
    check(y && y->init(nullptr) == ASIOTrue, "second instance init");
    ASIOBufferInfo bi[2] = {{ASIOFalse, 0, {}}, {ASIOFalse, 1, {}}};
    const ASIOError e = y->createBuffers(bi, 2, 144, &g_cb);
    printf("  second createBuffers: %ld '%s'\n", (long)e, errorOf(y).c_str());
    check(e != ASE_OK && errorOf(y).find("in use") != std::string::npos, "clear message");
    const uint64_t n = H.calls; pump(0.2);
    check(H.calls > n, "first instance unaffected");
    stop(); x->disposeBuffers();
    check(y->createBuffers(bi, 2, 144, &g_cb) == ASE_OK && y->disposeBuffers() == ASE_OK, "second instance works once the output is free");
    y->Release();
  }

  printf("10. repeated create, start, stop, dispose\n");
  {
    bool ok = true;
    DWORD h0 = 0;
    for (int i = 0; i < 25; i++) {
      if (i == 5) h0 = handles();
      ok &= create(i % 2 ? 256 : 144, 0) == ASE_OK && start() == ASE_OK;
      pump(0.05);
      ok &= stop() == ASE_OK && x->disposeBuffers() == ASE_OK && !H.afterStop;
    }
    const DWORD h1 = handles();
    printf("  handles %lu -> %lu\n", h0, h1);
    check(ok, "25 cycles");
    check(h1 <= h0 + 4, "no handle leak");
  }
  printf("%d passed, %d failed\n", g_passed, g_failed);
  return g_failed ? 1 : 0;
}

int wmain(int argc, wchar_t** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  o.dll = exeDir() + L"\\btd700_asio.dll";
  for (int i = 1; i < argc; i++) {
    const std::wstring s = argv[i];
    const wchar_t* v = i + 1 < argc ? argv[i + 1] : L"";
    if (s == L"--dll") o.dll = v, i++;
    else if (s == L"--registered") o.registered = true;
    else if (s == L"--frames") o.frames = _wtoi(v), i++;
    else if (s == L"--rate") o.rate = _wtoi(v), i++;
    else if (s == L"--seconds") o.seconds = _wtof(v), i++;
    else if (s == L"--amp") o.amp = std::clamp(_wtof(v), 0.0, 0.05), i++;
    else if (s == L"--load") o.load = std::clamp(_wtoi(v), 0, 90), i++;
    else if (s == L"--silent") o.silent = true;
    else if (s == L"--in") o.in = true;
    else if (s == L"--in-only") o.in = o.inOnly = true;
    else if (s == L"--no-ready") o.noReady = true;
    else if (s == L"--threaded") o.threaded = true;
    else if (s == L"--seq") o.seq = true;
    else if (s == L"--shared") o.shared = true;
    else if (s == L"--panel") o.panel = true;
    else if (s == L"--user-config") o.userConfig = true;
    else {
      printf("asio_test_host [--dll path | --registered] [--frames N] [--rate R] [--seconds S] [--amp 0..0.05] [--silent]\n"
             "               [--in] [--in-only] [--no-ready] [--threaded] [--load percent] [--seq] [--shared] [--panel] [--user-config]\n");
      return s == L"--help" ? 0 : 2;
    }
  }
  if (!o.userConfig) {
    const std::wstring d = exeDir() + L"\\testdata";
    CreateDirectoryW(d.c_str(), nullptr);
    SetEnvironmentVariableW(L"BTD700ASIO_DATA_DIR", d.c_str());
    WritePrivateProfileStringW(L"driver", L"EnableMic", o.in ? L"1" : L"0", (d + L"\\config.ini").c_str());
    WritePrivateProfileStringW(L"driver", L"ForceShared", o.shared ? L"1" : L"0", (d + L"\\config.ini").c_str());
    WritePrivateProfileStringW(L"driver", L"PreferredFrames", L"0", (d + L"\\config.ini").c_str());
  }
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  H.a = load();
  if (!H.a) return 2;
  char name[32] = "";
  H.a->getDriverName(name);
  printf("driver '%s' version %ld\n", name, (long)H.a->getDriverVersion());
  const int rc = o.seq ? sequenceTest() : playTest();
  H.a->Release();
  CoUninitialize();
  return rc;
}
