# BTD 700 ASIO

An unofficial ASIO driver for the Sennheiser BTD 700 USB-C Bluetooth dongle on Windows 11 x64. It runs in user mode on top of WASAPI and takes the dongle's output exclusively at 3 ms, the smallest buffer the device accepts.

## Install

The driver builds to td700_asio.dll. Register it with:

`powershell
# from an elevated PowerShell, in the source folder
.\install.ps1
`

Then restart your audio program and choose **BTD 700 ASIO**. In Voicemeeter, pick it as hardware output A1 and leave "Buffering ASIO" on the default.

To remove it, close programs that use it and run .\uninstall.ps1, or uninstall **BTD 700 ASIO** from Windows Settings > Apps. Settings and logs are kept.

The DLL is not code-signed, so Windows may show an "unknown publisher" or SmartScreen warning.

**No installers are released in this repository.** The .exe setup and .iss Inno Setup file are deliberately kept out of the repo for the time being. Build the DLL directly with CMake/MSVC and register it with .\install.ps1 (see **Build** below).

## Before you use it

- **Allow exclusive control in Windows.** Open the BTD 700 output's properties, Advanced tab, and tick "Allow applications to take exclusive control of this device". Without it the driver falls back to shared mode: 13 ms on the PC side instead of 3 ms.
- **Other apps go silent on the BTD 700** while a program uses the driver exclusively. Set ForceShared=1 if they must play too, at 13 ms.
- **The microphone is off by default.** Using it may switch the headphones to mono call quality. Turn it on in the control panel (48 kHz only).

## Settings

Use the driver's control panel (or run `btd700_panel.exe` standalone), or edit %LOCALAPPDATA%\BTD700ASIO\config.ini. Changes make the driver ask the host for a restart. The log is in logs\btd700asio.log in the same folder.

| Rate | Smallest = default | Largest | Step |
|---|---|---|---|
| 48 kHz | 144 (3 ms) | 2048 | 16 |
| 44.1 kHz | 144 (3.27 ms) | 2048 | 16 |
| 96 kHz | 288 (3 ms) | 2048 | 32 |

Whole-millisecond sizes (144, 192, 240, 480 at 48 kHz) are steadiest. A forced size of 128 is refused because the hardware cannot do it.

## Latency

At the default the PC side is 3 ms for a host that uses ASIO outputReady, otherwise 6 ms. **This is not the total delay.** The Bluetooth link adds more, and the driver cannot measure it.

## Build

`
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
`

The ASIO SDK is expected in ..\thirdparty\asiosdk\ASIOSDK; set -DASIOSDK_DIR=... for another place.

## Test

uild\Release\unit.exe needs no hardware and takes about 75 s. uild\Release\asio_test_host.exe uses the real dongle without registering the driver and plays a quiet tone for 5 s. Run one at a time.

| Option | Meaning |
|---|---|
| --frames N --rate R --seconds S | stream settings |
| --silent, --amp 0..0.05 | silence, or tone level |
| --in, --in-only | with the mic, or only the mic |
| --no-ready, --threaded, --load P | host without outputReady, host working on another thread, busy host |
| --shared | shared mode |
| --seq | host call sequences |
| --registered, --dll path | installed driver, or another DLL |
| --panel, --user-config | show the control panel, use your own settings |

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

Not tested: other hosts, long sessions, unplugging or disabling the real output (simulated only), and whether the mic carries sound (it delivered silence during the tests).

## Licence

BTD 700 ASIO is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.

Only three headers of the Steinberg ASIO SDK are used (siosys.h, sio.h, iasiodrv.h); they are not copied into this project. The SDK is licensed under either the proprietary Steinberg ASIO License or GPLv3. Private use is fine. To publish this driver, sign the Steinberg agreement or release it under GPLv3. ASIO is a trademark of Steinberg Media Technologies GmbH. This project is not connected with Sennheiser or Steinberg.

