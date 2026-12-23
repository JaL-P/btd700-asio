import sys
p=sys.argv[1]; s=open(p,encoding='utf-8').read()
a="- Do not switch the dongle's Bluetooth mode"
assert s.count(a)==1
s=s.replace(a,"""- KNOWN BLOCKER: Voicemeeter (voicemeeter8x64.exe) currently holds the BTD 700 render endpoint, so output init returns 0x8889000A AUDCLNT_E_DEVICE_IN_USE. Do NOT close, kill or reconfigure Voicemeeter or any other user app; the lead is asking the user to release it. Retry the output each time you test. If it is still busy, test everything else (build, COM/ASIO contract, capture, error handling for a busy device) and state plainly that output latency and glitch-free sizes are UNMEASURED; then keep the default at a conservative 5 ms with 3 ms selectable. The driver must return a clear 'device in use by another app' error message in this case.
- Measured so far: capture ran at 3 ms exclusive (144 frames at 48 kHz) for 25 s with no discontinuities or timeouts; 1 and 2 ms requests were rejected; shared mode is fixed at 10 ms on both endpoints. Render accepts 44.1/48 kHz at 16 or packed 24 bit, and 96 kHz at packed 24 bit.
- Keep commands quick: run independent slow steps in parallel, except audio tests on the BTD 700, which must run one at a time.
"""+a)
open(p,'w',encoding='utf-8',newline='\n').write(s)
