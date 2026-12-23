# BTD 700 ASIO: implementation spec

Goal: the lowest PC-side latency that is measured glitch-free on the Sennheiser BTD 700 (USB VID_3542 PID_3001), for any headphones paired with it. User-mode only: an in-process COM DLL implementing `IASIO` on top of WASAPI.

Status: implemented. This file was updated to match the code and the user's later decisions: the host is Voicemeeter Potato (output A1), playback comes first, and the microphone is off by default. Test results are in README.md.

Paths below are relative to this directory. `probe/` holds the measurement tools and results, `thirdparty/` the ASIO SDK.

## 1. Measured facts the design rests on

| Fact | Source |
|---|---|
| Exclusive event mode: under 3 ms is rejected (0x88890020). Render accepted every tested size from 3 ms up: 144/160/192/240/256/512/1024/2048 at 48k, 133/160/256/512 at 44.1k, 288/320/512 at 96k. Capture initialised at 144..4096 | `probe/lat2.txt`, `lat3.txt`, `sizes.txt`, `disc.txt` |
| 144 frames, 48k/24, 45 s, silence: all intervals on time after start-up; p99 3.109 ms, min 2.565 ms | `lat3.txt` |
| Sizes that are not whole milliseconds jitter by up to ~1 ms (160 frames: p99 4.17 ms against 3.33 nominal; 133 at 44.1k: p99 4.00 against 3.016). Likely USB 1 ms frame quantisation | `sizes.txt` (2 s runs) |
| Start-up: first render event ~0.4 ms after `Start`, second ~4 ms later than one period | `lat3.txt` |
| Mic: 1 ch, 16-bit, 8/16/32/48 kHz only. First event 25-50 ms after `Start` | `info.txt`, `excl.txt`, `lat2.txt` |
| Output 48k/16 plus mic at 3 ms: 12 s clean; clocks +18.1 and +18.0 ppm vs QPC. Output 48k/24 plus mic: 60 s clean through the driver (README.md) | `lat2.txt` |
| Shared mode period is fixed at 10 ms on both endpoints | `info.txt` |

All of these were event-timing tests with silence and light load. None was a listening test.

## 2. Identity and toolchain

- C++20, CMake >= 3.24, MSVC v143, x64, static CRT (`/MT`), `/W4 /permissive- /utf-8`, `UNICODE`, `NOMINMAX`. No ATL.
- Output: `btd700_asio.dll`. Libraries: `ole32 avrt winmm advapi32 user32 shell32 uuid mincore`.
- Driver name: `BTD 700 ASIO`. Version: 1 (`getDriverVersion`).
- CLSID: `{7F5CCDC4-D3E8-41FD-B81C-ADF4C3E353F2}`

```cpp
inline constexpr CLSID CLSID_Btd700Asio =
  {0x7F5CCDC4,0xD3E8,0x41FD,{0xB8,0x1C,0xAD,0xF4,0xC3,0xE3,0x53,0xF2}};
```

- SDK path: cache variable `ASIOSDK_DIR`, default `thirdparty/asiosdk/ASIOSDK`. Only `common/asiosys.h`, `asio.h` and `iasiodrv.h` are included, after `<windows.h>` and `<unknwn.h>`. No SDK source is compiled or copied into the project.
- Licence: SDK 2.3.5 is dual licensed (Steinberg agreement or GPLv3). Personal use is fine; publishing needs one of the two. Port no OpenWave (MIT) or FlexASIO code without its notice.
- x86 is optional, not in v1. The code must stay x86-clean: a 32-bit build is a second DLL registered through the 32-bit `regsvr32` (WOW6432Node). MSVC gives IASIO `__thiscall`, which is what 32-bit hosts expect.

## 3. File layout

```
CMakeLists.txt
src/guids.h            CLSID, names, version
src/dllmain.cpp        DllMain (module handle only), class factory, exports, registration
src/btd700_asio.def    DllGetClassObject DllCanUnloadNow DllRegisterServer DllUnregisterServer, all PRIVATE
src/driver.{h,cpp}     Btd700Asio : IASIO, state machine, no WASAPI calls
src/endpoints.{h,cpp}  discovery, state, format probing, error diagnosis
src/backend.h          IDeviceStream, IBackend, IPlatform: what the engine and driver need from Windows
src/wasapi.{h,cpp}     exclusive and shared implementations of those interfaces
src/engine.{h,cpp}     audio thread, pre-roll, buffer switching, timing, statistics
src/fifo.h             capture FIFO and phase decision (header only, no Windows dependency)
src/convert.h          sample conversion (header only)
src/core.h             state shared by the driver object and the worker
src/shared.h           lock-free state shared with the audio thread, event ring
src/sizes.h            rates and buffer sizes
src/worker.cpp         control thread: notifications, reset requests, config watch, log drain
src/config.{h,cpp}     INI file
src/log.{h,cpp}        file log
src/panel.{h,cpp,rc}   controlPanel dialog
test/asio_test_host.cpp  CLI host (section 14)
test/unit.cpp          fifo, conversion and engine tests on a simulated backend
install.ps1 / uninstall.ps1   copy to %ProgramFiles%\BTD700ASIO, regsvr32; must be run elevated by the user
```

## 4. COM and registration

- `IClassFactory` written by hand. `CreateInstance` rejects aggregation. ASIO has no separate IID: `QueryInterface` returns the `IASIO*` for `IID_IUnknown` and for our CLSID, otherwise `E_NOINTERFACE`.
- Atomic refcounts for the object and the module. `DllCanUnloadNow` returns `S_OK` only with no objects, no factory locks and no live worker thread.
- `ThreadingModel=Apartment`, as the Audient, FiiO and Voicemeeter drivers use. An MTA host cannot create it this way because IASIO has no proxy; that matches existing drivers. All state must still be thread-safe, because hosts call from several threads.
- `DllRegisterServer` writes the native registry view, checks every result, and rolls back on failure:

```
HKLM\SOFTWARE\Classes\CLSID\{7F5CCDC4-...}                  (Default)="BTD 700 ASIO"
HKLM\SOFTWARE\Classes\CLSID\{7F5CCDC4-...}\InprocServer32   (Default)=<full DLL path>  ThreadingModel="Apartment"
HKLM\SOFTWARE\ASIO\BTD 700 ASIO                             CLSID="{7F5CCDC4-...}"  Description="BTD 700 ASIO"
```

- This is the machine half of HKCR; write to HKLM explicitly so nothing lands in HKCU. It needs elevation: return `E_ACCESSDENIED` when refused. `DllUnregisterServer` deletes exactly these keys and treats missing ones as success.
- `init`, `createBuffers` and the class factory catch out-of-memory exceptions. Other entry points allocate at most short strings.
- Truncate strings safely: name 32 bytes, error 124 bytes, both including the terminator.

## 5. Endpoint discovery

1. Enumerate render and capture endpoints in the states ACTIVE, DISABLED and UNPLUGGED.
2. A BTD 700 endpoint has `VID_3542&PID_3001` (case-insensitive) in the property `{b3f8fa53-0004-438e-9003-51a46e139bfc},2`. This was checked with `probe/disc.cpp` and works for inactive endpoints too. It also excludes the MOMENTUM 4, which has the same VID and PID_1000. Fallback if no endpoint has that property: friendly name contains `BTD 700`.
3. Ignore `NOTPRESENT` endpoints (stale entries from another port exist on this PC). Never hardcode or rely on an ID or the `2-` prefix.
4. Choose render: config `RenderId` if set, else the dongle whose USB instance ID (`USB\VID_3542&PID_3001\serial`, found by walking up from the endpoint's or HID interface's device node) is in `Dongle` (never replaced by another), else the best match by state (ACTIVE, DISABLED, UNPLUGGED), and among equals the output that buffers exist for, then the Windows default. The container ID is not used: the dongle inherits it from its built-in hub, which has no serial number, so it belongs to the USB port. An inactive match is kept for diagnosis.
5. Choose capture: config `CaptureId`, else the ACTIVE match on the same dongle as render; none if `RenderId` names an output that is missing. The mic is optional.
6. Probe formats once with `IsFormatSupported(EXCLUSIVE)` and cache them. If probing fails (not merely "unsupported"), use the section 7 table.

`init(sysHandle)`: accept NULL and keep the HWND only for the panel. It returns ASIOTrue if a render endpoint is ACTIVE, or if only a mic is ACTIVE (input-only). Otherwise it returns ASIOFalse with a section 12 message. It does not open a stream. Calling it twice is harmless.

## 6. Channels

- Outputs: 2 (`Left`, `Right`). Inputs: 0 by default, 1 (`Mic`) with `EnableMic=1`. Group 0. Type `ASIOSTInt32LSB` everywhere, whatever the device format.
- `getChannels` reports 0 inputs when the mic is missing or disabled, when config `EnableMic=0`, or when the rate is not 48000. If neither direction exists, return `ASE_NotPresent`.
- **The mic is opened only when `createBuffers` includes an input channel.** Opening it may push the headphones into mono call quality, so `EnableMic` defaults to 0 and a host that enables every input cannot open it by accident. The panel or config turns it on.
- `isActive` is true only for channels in the current `createBuffers` set.

## 7. Rates and formats

| Rate | Output device format, in order | Mic |
|---|---|---|
| 48000 (default) | 24-bit packed, 16-bit | 16-bit mono |
| 44100 | 24-bit packed, 16-bit | not available |
| 96000 | 24-bit packed | not available |

- Config `OutputBits=auto|24|16` overrides the order. If the 48k/24 + mic stability test glitches where 48k/16 does not, make 16-bit the automatic choice for duplex only.
- v1 has no resampler. The mic has no 44.1/96k format, so those rates are output-only. A `createBuffers` with an input at such a rate returns `ASE_InvalidParameter` with "The BTD 700 microphone works at 48000 Hz only."
- `canSampleRate`: `ASE_OK` if the cached probe has a format, else `ASE_NoClock`. An input-only device supports 48000 only.
- `setSampleRate`: 0 (external clock) or an unsupported rate returns `ASE_NoClock`. The same rate is a no-op. With no buffers, store it. With buffers that are not running, no input and a size valid at the new rate, the next `start` reopens the device at that rate. Otherwise store it as pending, return `ASE_OK`, and request a reset; the running stream keeps its old rate.
- `getClockSources`: one source, "Internal", current. `setClockSource`: only 0 is valid.
- Conversion: Int32 to 24-bit packed rounds and saturates. Int32 to 16-bit adds TPDF dither (per-channel xorshift, no allocation) and saturates. Pure digital silence stays silence. Mic int16 to Int32 is a shift by 16.
- Windows endpoint volume still applies through the device's own volume control. Do not touch it.

## 8. Buffer sizes

| Rate | min | preferred | max | granularity |
|---|---|---|---|---|
| 48000 | 144 (3.000 ms) | 144 | 2048 | 16 |
| 44100 | 144 (3.265 ms) | 144 | 2048 | 16 |
| 96000 | 288 (3.000 ms) | 288 | 2048 | 32 |

- The maximum is 2048 because Voicemeeter's forced ASIO sizes go from 128 to 2048. 128 is below the hardware minimum: it is refused with `ASE_InvalidMode` and a message naming the minimum, and the driver stays usable.
- These grids contain the whole-millisecond sizes 144/192/240/480 and also 256/512/1024.
- 44.1k could go down to 133 frames, 0.25 ms lower, but then no useful step also reaches 256 and 512. 48k at 144 is the lowest-latency choice.
- Prefer whole-millisecond sizes in documentation and the panel, because they have less event jitter.
- Compute min as max(table, `GetDevicePeriod` minimum rounded up to the grid). Config `PreferredFrames` changes only the preferred value, clamped to the grid.
- `createBuffers` accepts any grid size; other sizes return `ASE_InvalidMode`. In exclusive mode the **ASIO buffer is the WASAPI period**: `period = round(1e7 * N / rate)`, and `GetBufferSize` must return exactly N. On `AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED`, get the aligned size, activate a new client and retry; if the result is not N, treat that format as unusable.

## 9. Opening streams

Render, for each format in order:
1. Exclusive + `EVENTCALLBACK`, period N.
2. On `DEVICE_IN_USE`, wait 200 ms and retry once (the previous session may still be closing).
3. On `EXCLUSIVE_MODE_NOT_ALLOWED`, or a second `DEVICE_IN_USE`, go to shared mode if config `AllowShared=1` (default):
   - `IAudioClient3` when the mix format rate equals ours and the reported minimum period is below the default period. This never applies with today's 10 ms fixed period, but may with other firmware.
   - Otherwise ordinary shared mode, float32 stereo at our rate, `EVENTCALLBACK | AUTOCONVERTPCM | SRC_DEFAULT_QUALITY`.
4. If shared also fails with `DEVICE_IN_USE`, fail with "in use by another app".

Config `ForceShared=1` skips exclusive mode for hosts that must share the output. If Windows refuses exclusive mode, the panel says so.

Mic: the same order with 16-bit mono. The mode is chosen per direction. If the output opens but the mic does not, `createBuffers` fails with a mic-specific message; it never quietly delivers silence.

Rules:
- Check every HRESULT. **Never touch the out-pointer of a failed `Activate`.** The probes crash there; do not copy that code.
- Opening the device exclusively silences other apps that use the BTD 700. Release it in `disposeBuffers`.
- Log the mode, format, period and HRESULT of each attempt. Shared mode must be visible in the panel and log, because it adds at least one 10 ms period.

## 10. Audio thread

One thread per `createBuffers`..`disposeBuffers` cycle. It opens, runs and closes all streams, so the host's COM apartment never matters. It uses `CoInitializeEx(MTA)`, MMCSS `Pro Audio` with `AVRT_PRIORITY_CRITICAL`, and falls back to `THREAD_PRIORITY_TIME_CRITICAL`. Do not change the host's process priority or timer resolution.

`createBuffers` starts the thread, waits for the open result, and only then fills in the host's buffer pointers. In the thread's running loop: no locks, allocation, file access, COM enumeration or logging other than the event ring.

Wait set: command event, render event, capture event (duplex), timeout 50 ms. All auto-reset. Output-only never creates or waits for anything related to the mic.

### 10.1 State machine

`Loaded -> Initialized -> Prepared -> Running`, plus the flag `Lost`. Guarded by a control mutex that is never held while calling the host and never taken by the audio thread.

- `createBuffers`: valid in Initialized. In Prepared or Running return `ASE_InvalidMode`. Validate everything first (count > 0, channel in range, no duplicates, non-null callbacks and `bufferSwitch`, size). Copy the callbacks struct. Allocate two zeroed, 64-byte aligned halves per channel.
- `start`: Prepared only. Resets position, statistics and FIFO. Returns once `IAudioClient::Start` has succeeded, without waiting for pre-roll. On a restart, call `Reset` and prime again; if that fails, reopen once.
- `stop`: signals the thread, which also ends any `outputReady` wait, and waits for its acknowledgement. **No callback runs after `stop` returns.** Log if this takes over 2 s, but keep waiting. In Prepared it returns `ASE_OK`.
- `stop` called from inside `bufferSwitch` sets the flag and returns; no further callback follows. `disposeBuffers` from inside `bufferSwitch` returns `ASE_InvalidMode`.
- `disposeBuffers`: stops if needed, closes the devices, joins the thread, frees the buffers. All of these keep working when `Lost`.

### 10.2 Start-up

1. Fill one render buffer with silence. Start the mic first if used, then render.
2. Pre-roll: write silence on each render event. Leave pre-roll after at least 4 events when the last two intervals are both within 1.2 ms of N, or after 16 events. That absorbs the measured late second event.
3. With a mic, also wait until 2 capture packets have arrived and the phase is decided (10.4), but at most 500 ms. After that, start anyway with silent input and prime the FIFO when the mic arrives. Log it; it does not count as an xrun.
4. The first `bufferSwitch` has index 0 and sample position 0. Statistics start here.

### 10.3 Output path, no extra queue

The host's buffer half is converted straight into the pointer from `IAudioRenderClient::GetBuffer`.

Mode A, host uses `outputReady` (**latency N**). On the last pre-roll event, write half 1, which the host filled before `start`. Then per render event:
1. Read the mic FIFO into input half `i`.
2. Call the host with index `i`.
3. Wait until the host has called `outputReady` for this switch. It has usually done so before returning, so no kernel wait happens.
4. Convert half `i` into the device buffer and toggle `i`.

Mode B, host never calls `outputReady` (**latency 2N**, as the ASIO rules require). Per event: first write half `1-i`, then read the mic, call the host with `i`, and toggle. The device is fed before the host runs.

- `outputReady()` always returns `ASE_OK`, sets the "host uses it" flag, increments an atomic counter and sets an event. Hosts normally call it once before `start`, which selects mode A. The first call sends `kAsioLatenciesChanged`, whenever it comes, because `getLatencies` may already have been read. If it comes while running, change to mode A at the next switch (this drops one block at stream start).
- Mode A deadline: `period - 0.6 ms` after the event, using a `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` timer in the wait set. Normal wait timeouts are too coarse for a 3 ms period. If missed, write silence, never old data, and count `hostLate`. After a miss one call is still owed: the next call from another thread counts for the late block, not for the current one. A call made inside `bufferSwitch` always counts for the current block. A cycle without any call keeps the debt, because the host is then most likely still busy with the late block. If a host really skipped a call, the debt is dropped after 3 cycles that each brought exactly one call, so later blocks are not shifted for good. After 8 misses in a row, fall back to mode B and send `kAsioLatenciesChanged`.
- If the host itself returns after the next event was due, count `hostOverrun`.
- Unused output channels are written as silence.
- Input-only: the same loop, driven by the capture event, with no render stream.

Shared render: on each event run `while (padding < E) { switch; write N }`, where E is the engine period in frames at our rate. The stream buffer must hold at least E + N. No additional ring. With N < E the callbacks come in bursts; that is expected and must be logged once.

### 10.4 Mic alignment and drift

Render is the master clock. On every wake, drain all capture packets into a preallocated single-thread FIFO (at least 8 blocks, and at least 100 ms). On a render event, drain again and then take N frames.

Both endpoints are on one USB device and measured equal rates, so there is no resampler. What varies is the phase: a mic packet landing at nearly the same moment as the render event would sometimes be missed. So decide the reserve R once, during pre-roll:

- `age` = time from the newest capture event to the render event, median over at least 3 render events.
- Margin m = 1.0 ms for whole-millisecond sizes, 1.25 ms otherwise (from the measured interval extremes).
- Both streams exclusive and `m <= age <= period - m`: **R = 0**.
- Both exclusive but outside that window: R = N if the newest packet has just arrived, or R = 0 if it is still due. Both give about 2N in total and survive the packet landing on either side of the render event.
- Either stream shared: R = 2E if a mic packet has just arrived at the first read, else E + N. Blocks are read in bursts, and the packet may be late next time.

Trim the FIFO so that R frames remain after the first read. Then guard it:
- Underflow: hand the host silence for the missing part, count `micUnder`, set R = max(R, N) and re-prime.
- If the minimum level over 1 s stays at least N above R, drop the oldest frames back to R and count `micOver`. This covers scheduling gaps and any real drift.
- `BUFFERFLAGS_SILENT` means write zeros. Data-discontinuity flags are not counted.
- If corrections happen regularly in the long test, the clocks do drift: revisit with an adaptive resampler on the mic path only.

### 10.5 Late events

Take QPC at each wake. After pre-roll, an interval over 1.5 periods counts as `lateEvents`, and `missed += round(interval/period) - 1`. For whole-millisecond sizes this matches the probe's definition. Late events are the best available underrun indicator, not proof of an audible glitch. Send `kAsioOverload` if the host supports it, at most once per second, from the worker.

## 11. Latency, position and time info

`getLatencies`, frames, PC/USB buffering only:

| | Exclusive | Shared |
|---|---|---|
| Output, `outputReady` used | N | E + N |
| Output, not used | 2N | E + 2N |
| Input | 2N (upper bound: N + phase + R) | 2E + 2N |

- At 48k/144 this gives 3 ms output with `outputReady`, 6 ms without, and 6 ms input. Valid before `createBuffers` too, using the preferred size and exclusive mode. Return 0 for a direction that does not exist.
- **Bluetooth delay is not included and cannot be measured by the driver.** State this in the panel, log, test output and readme, and never call the figure "total latency". The manual quotes roughly 30-100 ms for gaming modes; that is the vendor's figure, not ours.
- Shortly after start the driver logs `framesWritten before this block - IAudioClock position`. That is when a new block starts to play. Measured: 144 samples at N = 144, so no extra USB delay is visible and `kUsbPipelineFrames` is 0. The device clock may itself not show delay inside the dongle.

`getSamplePosition`: position is 0 at the first switch and then +N per switch. The timestamp is the event time in ns on the `timeGetTime` timebase: `QueryInterruptTimePrecise` plus an offset taken once at `start`. Publish both as one atomic snapshot (seqlock). Before the first switch or when stopped, return `ASE_SPNotAdvancing`. Fill `hi`/`lo` explicitly.

`bufferSwitchTimeInfo` is used only if it is non-null and `asioMessage` is non-null and returns 1 for `kAsioSupportsTimeInfo`, asked once in `createBuffers`. Zero the struct, then set `kSystemTimeValid | kSamplePositionValid | kSampleRateValid`. Otherwise use `bufferSwitch`. `directProcess` is ASIOTrue.

`future`: `kAsioCanTimeInfo` returns `ASE_SUCCESS`, all others `ASE_InvalidParameter`.

## 12. Device loss, reset and messages

Worker thread (MTA, normal priority), alive from `init` to the final release. It owns the `IMMNotificationClient`, the config watch and the log drain. Notification callbacks only set flags and signal it.

**Loss** is any of: no render event for max(100 ms, 4 periods) while running (the same for the driving stream in input-only); or `AUDCLNT_E_DEVICE_INVALIDATED`, `RESOURCES_INVALIDATED`, `SERVICE_NOT_RUNNING` or any other failure from a stream call. The audio thread stops the clients, makes no more callbacks, sets `Lost`, signals the worker and waits for commands. The mic failing alone (stream error, or no packet for 1 s) does not stop the output: deliver silent input, log it and set the error text. Request a reset only if the mic had delivered data in this run, and only once until it has run for 10 s again or its endpoint state has changed. If data returns by itself, use it again.

**Worker reaction:**
1. Look up the endpoint state and set the error text.
2. Endpoint ACTIVE: send `kAsioResetRequest` at once. Not ACTIVE: send it when it becomes ACTIVE or after 1 s, whichever is first, and once more when it becomes ACTIVE again while this instance still exists. The loss counts as settled only when `createBuffers` or `start` succeeds. If one of them fails because the device is absent, invalidated or busy, wait again and send another reset. Requests are at least 0, 1, 2, 4 .. 30 s apart; the delay drops to 1 s when the endpoint becomes ACTIVE again, and to 0 after 10 s of healthy running.
3. `createBuffers` always repeats discovery, so a host that disposes and recreates its buffers recovers. While the endpoint is off it returns `ASE_NotPresent`. A host that fully reloads the driver while the endpoint is off gets a failed `init` with a clear message and must select the driver again later.

Also request a reset for: endpoint format or exclusive-mode setting change (shared mode only), mic added or removed, a pending rate, and a changed config. If the newly chosen output is not ACTIVE, treat that as a loss, so that another request follows when it is. Ignore default-device changes. Combine triggers within 200 ms.

**Sending:** only from the worker, with no lock held, after `kAsioSelectorSupported` confirms the selector. Never tear anything down inside the call. The host may call `stop`, `disposeBuffers` or even the last `Release` from within it: the worker's state is therefore reference-counted, `Release` on the worker thread must not join itself, and the CRT keeps the DLL loaded until threads made with `_beginthreadex` have ended. Host callbacks stay valid for the worker until the final release, so a host that disposed its buffers after a loss is still told when the output returns.

| Situation | `getErrorMessage` text |
|---|---|
| No matching endpoint | `BTD 700 not found. Plug in the dongle.` |
| Endpoint DISABLED | `BTD 700 output is disabled in Windows. Enable it in Settings > System > Sound > All sound devices.` |
| Endpoint UNPLUGGED | `BTD 700 output is not connected. Check the dongle and headphones.` |
| `DEVICE_IN_USE` | `BTD 700 output is in use by another app that has exclusive control. Close that app or its audio.` |
| Mic versions | same text with `microphone` instead of `output` |
| Exclusive not allowed and shared failed | `BTD 700 output: exclusive mode is switched off in Windows and shared mode failed (0x........).` |
| Stopped while running | `BTD 700 stopped responding. The driver has asked the host to restart it.` (code in the log) |
| Other | `BTD 700 output could not be opened (0x........).` |

The driver never enables endpoints, changes defaults, closes other apps, or sends HID commands.

## 13. Config, panel, log

**Stream state.** While a host has buffers, the driver's worker writes the stream state every 250 ms to a named block, `Local\BTD700ASIO.stream.N` (`src/status.*`). It is readable by the logged-on user and goes away with the process. The panel polls these blocks every 500 ms, so it shows the same whether it runs in the host or as `btd700_panel.exe`.

- Config: `%LOCALAPPDATA%\BTD700ASIO\config.ini`, section `[driver]`, all optional: `Dongle`, `RenderId`, `CaptureId`, `EnableMic=0`, `PreferredFrames=0` (automatic), `OutputBits=auto`, `AllowShared=1`, `ForceShared=0`, `LogLevel=info`. Invalid values are logged and ignored. The worker watches the directory without subdirectories and requests a reset only if a parsed value really changed.
- `controlPanel`: a modal dialog owned by `sysHandle` if it is a valid window. Tabs: Status (device, mode, buffer, PC-side delay, capabilities, link, counters and last error), Settings, Info (notes, files) and About. OK applies the Settings tab. Returns `ASE_OK`.
- Log: `%LOCALAPPDATA%\BTD700ASIO\logs\btd700asio.log`. The subdirectory keeps log writes from triggering the config watch. UTF-8, timestamp, PID and TID, rotated to `.1` at 512 KB under a named mutex, `.1` deleted after 30 days, opened with shared write access because several hosts may log.
- The audio thread logs only through a preallocated single-producer ring of fixed-size records, drained by the worker every 250 ms. A full ring drops records and counts them. Repeated events are combined per kind (`src/repeats.h`): the first is written at once, the rest as one line every 10 s and when the stream ends.
- Every `stop` writes a summary: switches, interval p50/p99/max (from a fixed histogram), late, missed, hostLate, hostOverrun, mic counters, R and phase, mode and format.

## 14. Tests

### 14.1 Unit tests (`unit.exe`, no hardware)
- Conversion: limits, rounding, saturation, silence, dither range, exact 24-bit packing.
- FIFO: phase decision on both sides of the margin, underflow, trimming, wraparound.
- Engine on a simulated backend, using short real-time periods: index order 0,1,0,1; the pre-filled half 1 is played first in both modes; block k reaches the device after exactly N or 2N; late `outputReady`; host that never calls it, or skips the last call; `stop` during the wait; stop from inside the callback; event loss; failed `Activate`.

### 14.2 Test host

`asio_test_host.exe` loads the DLL next to it through `DllGetClassObject`, so it needs no registration or elevation; `--registered` uses `CoCreateInstance`. Options are in README.md. It uses its own settings folder (`testdata`), never the user's.

- Default: 5 s, 440 Hz at -40 dBFS, never above 0.05. Timing tests use `--silent`.
- `--seq` covers what hosts may do: 0 inputs, a refused 128 followed by 144, sizes 144/256/512/2048, repeated create and dispose, calls from different threads, stop inside the callback, rate changes, a host without `outputReady`, release while running, and a busy output.
- Exit code: 0 clean, 1 glitches, 2 could not open.

### 14.3 Hardware runs, strictly one at a time
Before each run check the endpoint state and sessions (`probe/usage.exe`). If the output is disabled or busy, report it and continue with the tests that do not need it.

1. Output, silence, 10 s each: 144, 192, 240, 256, 480 at 48k; 144 at 44.1k; 288 at 96k.
2. Output 144 frames, 60 s.
3. Output + mic, 144 frames, 48k/24, 60 s; repeat at 48k/16 if there are any late events or mic corrections.
4. Output 144 frames with `--load 50`, 10 s; `--no-ready`, 10 s; `--timeinfo`, 5 s.
5. `--cycles 20` with 0.3 s each: no hang, no leaked handles, device released every time.
6. `--in` alone, 5 s. Sine, 5 s.
7. Failure paths: hold the endpoint exclusively from a small helper of our own and check the "in use" message. Disabled and unplug cases are covered by the simulated backend; on hardware they need the user, since the driver work must not disable endpoints.

**Default buffer rule:** keep 144 if runs 2 and 3 show 0 late, 0 missed and 0 mic corrections. Otherwise use the smallest whole-millisecond size (192, 240, 480) that does over 60 s, and record the numbers in the readme.

Registration, real-host tests and listening tests come last. Registration needs an elevated prompt from the user.

## 15. Open points
- Voicemeeter, CPU load near the limit, audible quality and mic content are untested.
- Whether opening the mic changes the headphones to call quality depends on the headphones and Bluetooth mode, and has not been observed here.
- Cause of the endpoint becoming disabled at 14:45:41 is unknown.
- Whether a codec or mode change on the dongle interrupts the USB stream is unknown; section 12 handles it if it does.
- The registered path (`CoCreateInstance`, install.ps1) is untested because it needs elevation.
