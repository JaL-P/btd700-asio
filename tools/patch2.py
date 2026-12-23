import sys
p=sys.argv[1]; s=open(p,encoding='utf-8').read()
a="phase('Design')\nconst spec = await agent(`${CONTEXT}\n"
assert s.count(a)==1
s=s.replace(a,"""const LATENCY = `
USER PRIORITY: lowest latency, for any BTD 700 compatible headphones. When trade-offs arise, choose the lowest latency that is measured to be glitch-free on this device:
- Default to exclusive event-driven WASAPI at the smallest stable period; use IAudioClient3 small shared periods as the fallback before ordinary shared mode. Offer the smallest working buffer sizes to the host, with larger ones available.
- Avoid extra queueing: no added ring buffer or resampler in the output path unless required, and render straight into the device buffer where possible. Output-only operation must never wait on the mic. Opening the mic may push the headphones into mono call quality, so open capture only when the host actually creates input buffers.
- Pick the default buffer from measurement: test candidate sizes for ~10 s each, one at a time, and record callback jitter (p50/p99/max), late callbacks and underruns.
- Report getLatencies honestly for the PC/USB side. Bluetooth delay is not measurable from the driver: say so, and never present the PC-side number as total latency.
- Do not switch the dongle's Bluetooth mode, send HID vendor commands, or change Windows default devices or system settings.
`

"""+a+"${LATENCY}\n")
for h in ["Design spec is in ${PROJ}/DESIGN.md","Review the ASIO driver implementation in ${PROJ}","Apply the confirmed review findings below"]:
    assert s.count(h)==1,h; s=s.replace(h,"${LATENCY}\n"+h)
open(p,'w',encoding='utf-8',newline='\n').write(s)
