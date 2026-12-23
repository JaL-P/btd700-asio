import sys
p=sys.argv[1]; s=open(p,encoding='utf-8').read()
a="phase('Build')\nconst build = await agent(`${CONTEXT}\n"
assert s.count(a)==1
s=s.replace(a,"""const HOST = `
USER DECISIONS made after DESIGN.md was written. These override DESIGN.md where they differ; the build step must update DESIGN.md to match:
- The host is Voicemeeter Potato (voicemeeter8x64.exe, 64-bit), with this driver selected as hardware output A1. Headphones: Sennheiser Momentum 4. PLAYBACK IS THE PRIORITY.
- EnableMic defaults to 0, so getChannels reports 0 inputs and 2 outputs out of the box and the mic is never opened by a host that enables every input. EnableMic=1 in the config or panel turns it on. A 0-input driver must work through the whole ASIO call sequence.
- Voicemeeter facts, from VB-Audio's manual (text at ${ROOT}/thirdparty/vm-manual/potato.txt; search it for ASIO): A1 is the engine's master clock and uses up to the first 8 outputs. Its 'Buffering ASIO' option is either the driver's default size or a forced size, listed as 128 to 2048. The user's saved setting is default (asio='0', srasio='0'), so our preferred size, 144, should be used. A forced 128 is below the hardware minimum: refuse it cleanly with a clear error and leave the driver usable for a following createBuffers at another size. It may also open our control panel.
- Hosts may query or create the driver, dispose and re-create buffers repeatedly, and call from different threads. Cover those sequences, 0 inputs, a refused 128 and sizes 144/256/512 in the test host.
- Do not start, stop or reconfigure Voicemeeter. The lead will arrange the real Voicemeeter test with the user, so report Voicemeeter compatibility as untested.
`

"""+a+"${HOST}\n")
for h in ["Review the ASIO driver implementation in ${PROJ}","Apply the confirmed review findings below"]:
    assert s.count(h)==1,h; s=s.replace(h,"${HOST}\n"+h)
open(p,'w',encoding='utf-8',newline='\n').write(s)
