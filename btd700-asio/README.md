# BTD 700 ASIO

An unofficial [ASIO](https://www.steinberg.net/developers/) driver for the [Sennheiser](https://www.sennheiser-hearing.com/) BTD 700 USB-C Bluetooth dongle on Windows 11 x64. It runs in user mode on top of WASAPI and takes the dongle's output exclusively at 3 ms, the smallest buffer the device accepts.

## Features

- 48, 44.1 and 96 kHz, 24-bit output, with buffers from 3 ms
- Exclusive mode, falling back to Windows shared mode if it is refused
- Optional microphone input at 48 kHz
- Control of the dongle's Bluetooth link: Standard, Gaming or Broadcast mode, transport, and codec, with the audio quality it reports
- A dongle list for PCs with more than one BTD 700
- Recovery after the output is disabled, unplugged or taken by another program
- A control panel in the Start menu that shows whether an ASIO stream is active

## Install

No installer is published yet, so build the driver first (see [Build](#build)). Close programs that use the driver, then run this in PowerShell as administrator:

```
powershell -ExecutionPolicy Bypass -File .\install.ps1
```

It copies the driver and control panel to `C:\Program Files\BTD700ASIO`, registers the driver and adds **BTD 700 ASIO Control Panel** to the Start menu. Run it only from a folder you trust, because it installs the built files as administrator.

Then restart your audio program and choose **BTD 700 ASIO**. In [Voicemeeter](https://voicemeeter.com/), pick it as hardware output A1 and leave "Buffering ASIO" on the default.

To remove it, close programs that use it and run `uninstall.ps1` the same way. Settings and logs are kept. If you installed it with a setup program instead, uninstall it from Windows Settings > Apps.

## Before you use it

- **Allow exclusive control in Windows.** Open the BTD 700 output's properties, Advanced tab, and tick "Allow applications to take exclusive control of this device". Without it the driver falls back to shared mode: 13 ms on the PC side instead of 3 ms.
- **Other apps go silent on the BTD 700** while a program uses the driver exclusively. Set `ForceShared=1` if they must play too, at 13 ms.
- **The microphone is off by default.** Using it may switch the headphones to mono call quality. Turn it on in the control panel (48 kHz only).

## Control panel

Open **BTD 700 ASIO Control Panel** from the Start menu at any time, or use your audio program's button for the ASIO control panel.

| Tab | Contents |
|---|---|
| Status | The stream, supported rates and buffer sizes, devices, Bluetooth link, late device events and possible dropouts |
| Settings | Dongle, default sample rate and buffer size, microphone, Bluetooth link |
| Info | Usage notes, and buttons for the settings and logs folders |
| About | Version and credits |

The **State** line covers every program you are running that uses this driver, and updates twice a second:

| State | Meaning |
|---|---|
| Active in *program* (green) | Audio is streaming, in exclusive or shared mode as shown |
| Not active, ready in *program* (red) | The program has opened the driver but is not playing |
| Not active (red) | No program has the driver open |

Output and Microphone are green when available and red when switched off, disabled or disconnected. They, and the Bluetooth link, are read when the panel opens.

## Settings

Use the Settings tab, or edit `%LOCALAPPDATA%\BTD700ASIO\config.ini`. Changes make the driver ask the host for a restart. The log is in `logs\btd700asio.log` in the same folder. At 512 KB it moves to `btd700asio.log.1`, replacing the previous one, which is also deleted after 30 days.

**Dongle** (`Dongle`) chooses which BTD 700 to use when several are connected. "Automatic" takes one that is active, preferring the Windows default output. A chosen dongle is remembered by its serial number, so it can move to another USB port, and the driver never switches to a different one if it is missing. "Automatic" stays with the dongle that is playing while it is connected. The Bluetooth settings always apply to the dongle selected in the list. The choice applies to every program that uses the driver. **Not yet tested with two dongles.**

**Default sample rate** (`SampleRate`) is the rate a program finds when it opens the driver; it can still choose another. In Voicemeeter, with "ASIO SR" on Default, this setting is meant to decide the rate of A1.

| Rate | Smallest = default | Largest | Step |
|---|---|---|---|
| 48 kHz | 144 (3 ms) | 2048 | 16 |
| 44.1 kHz | 144 (3.27 ms) | 2048 | 16 |
| 96 kHz | 288 (3 ms) | 2048 | 32 |

Whole-millisecond sizes (144, 192, 240, 480 at 48 kHz) are steadiest. A forced size of 128 is refused because the hardware cannot do it.

### Bluetooth link

The control panel can switch the dongle between Standard, Gaming and Broadcast, so the Sennheiser app is not needed for that. The panel shows the mode the dongle reports, and OK applies a change. Switching can interrupt the sound, and in Broadcast only headphones that have joined the broadcast can hear it.

In Standard and Gaming modes it can also change the transport (Bluetooth Classic or LE Audio) and the codec, from those the dongle offers for the connected headphones. After changing mode or transport, open the panel again to choose a codec. "Automatic" transport means the dongle may use either. "Audio quality" is what the dongle reports. With 96 kHz input and a Momentum 4 on aptX Adaptive it showed 48 kHz in Gaming and 96 kHz in Standard, so it appears to describe the Bluetooth link. **Changing transport or codec is not yet tested on the real dongle.** Close the Sennheiser app while using these controls.

The commands are not documented by Sennheiser. They come from [btd700-tray](https://github.com/phatnguyen-v1/btd700-tray) (MIT, see `THIRD-PARTY-NOTICES.txt`), cross-checked with [th4656/btd700](https://github.com/th4656/btd700), and a firmware update could break them. Switching between all three modes has been used on the real dongle with firmware current in December 2026.

## Latency

At the default the PC side is 3 ms for a host that uses ASIO `outputReady`, otherwise 6 ms. **This is not the total delay.** The Bluetooth link adds more, and the driver cannot measure it.

## Build

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Download the ASIO SDK from [Steinberg](https://www.steinberg.net/asiosdk) and put it in `thirdparty\asiosdk\ASIOSDK`, next to this file or one folder up, or set `-DASIOSDK_DIR=...`. It is not part of this repository.

## Test

`build\Release\unit.exe` needs no hardware and takes about 75 s. `build\Release\asio_test_host.exe` uses the real dongle without registering the driver and plays a quiet tone for 5 s. Run one at a time.

| Option | Meaning |
|---|---|
| `--frames N --rate R --seconds S` | stream settings |
| `--silent`, `--amp 0..0.05` | silence, or tone level |
| `--in`, `--in-only` | with the mic, or only the mic |
| `--no-ready`, `--threaded`, `--load P` | host without `outputReady`, host working on another thread, busy host |
| `--shared` | shared mode |
| `--seq` | host call sequences |
| `--registered`, `--dll path` | installed driver, or another DLL |
| `--panel`, `--user-config` | show the control panel, use your own settings |

Results on 2026-12-22, exclusive mode, 24 bit. "Clean" means no late or missed device events, late host buffers or mic corrections. It is a timing check, not a listening test.

| Run | Interval p50 / p99 / max (ms) | Result |
|---|---|---|
| 48 kHz, 144, 60 s | 3.00 / 3.12 / 3.84 | clean |
| 48 kHz, 144, with mic, 60 s | 3.00 / 3.60 / 3.70 | clean |
| 48 kHz, 144, host 60 % busy, 10 s | 3.00 / 3.12 / 3.30 | clean |
| 48 kHz, 192, 10 s | 4.00 / 4.12 / 4.87 | clean |
| 48 kHz, 256, 10 s | 5.00 / 6.09 / 6.43 | clean |
| 48 kHz, 512, 10 s | 10.99 / 11.12 / 11.23 | clean |
| 44.1 kHz, 144, 10 s | 3.00 / 4.05 / 4.26 | clean |
| 96 kHz, 288, 10 s | 3.00 / 3.13 / 3.42 | clean |

An earlier build also ran clean for 11 s with 6 other busy processes.

The driver has also been used in Voicemeeter Potato as output A1 at 48 kHz, 144 samples, with clean sound reported by the user.

Not tested: other hosts, long sessions, the Setup program and uninstalling, unplugging or disabling the real output (simulated only), and whether the mic carries sound (it delivered silence during the tests).

## Licence

Copyright (C) 2026 JaLP. This driver is free software under the GNU General Public License, version 3 or later; see [LICENSE](LICENSE). It comes with no warranty.

- **Steinberg ASIO SDK:** used under its GPLv3 option. Three headers are included when building (`asiosys.h`, `asio.h`, `iasiodrv.h`), and the ASIO Compatible logo is the unmodified artwork from the SDK, which has its own usage guidelines.
- **btd700-tray** by phatnguyen-v1 (MIT): the Bluetooth control in `src/dongle.cpp` is based on it; see [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).

ASIO is a registered trademark of Steinberg Media Technologies GmbH. This project is not connected with [Sennheiser](https://www.sennheiser-hearing.com/) or [Steinberg](https://www.steinberg.net/).
