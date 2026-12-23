# Changelog

## 1.2.0 (2026-12-23)

- The Status tab updates while it is open and shows an active stream in any program, also when the panel is opened from the Start menu.
- The state, output and microphone are dark green when active and red when not.
- The About tab links to the source code, the projects behind the Bluetooth controls, Sennheiser and Steinberg.
- Status values and links are bold.
- Supported sample rates and buffer sizes moved from the Info tab to the Status tab.
- The Info tab opens the settings and logs folders instead of listing file paths.
- `install.ps1` adds the control panel to the Start menu, and `uninstall.ps1` removes both.
- Logging: repeated stream events are combined into one line every 10 seconds, a line no longer allocates memory, the two log files are limited to about 512 KB each, and the previous one is deleted after 30 days.
- Licensed under GPLv3 or later instead of MIT.

## 1.1.0 (2026-12-22)

- The control panel has four tabs: Status, Settings, Info and About.
- The official ASIO Compatible logo in the About tab.
- A dongle list in the control panel, for PCs with more than one BTD 700. The Bluetooth settings follow the selected dongle.
- Config and log file paths in the Info tab are now clickable.
- Project licensing clarified for GitHub publication:
  - Added MIT License at LICENSE.
  - Updated THIRD-PARTY-NOTICES.txt with ASIO SDK dual-license details.
  - README Licence section rewritten with clear redistribution guidance.
  - Installer now includes LICENSE file.

## 1.0.1 (2026-12-22)

- Transport and codec are no longer greyed out in Gaming mode. The lists show what the dongle offers there.

## 1.0.0 (2026-12-22)

First release. Same code as the build that was numbered 1.3.1.

- Transport shows "Automatic" when the dongle may use either Bluetooth Classic or LE Audio. It was blank before.

## Before 1.0

These builds were renumbered on 2026-12-22. Their installers in `dist/pre-1.0` were renamed but not rebuilt, so Windows and the setup program still show the old number.

| Version | Old number | Changes |
|---|---|---|
| 0.4.0 | 1.3.0 | Transport, codec and audio quality in the control panel |
| 0.3.0 | 1.2.0 | Default sample rate setting |
| 0.2.0 | 1.1.0 | Audio link mode (Standard, Gaming, Broadcast) in the control panel |
| 0.1.0 | 1.0.0 | First build: exclusive 3 ms playback, optional microphone, recovery after device loss |
