import sys
d=sys.argv[1]+'/'
def ed(f,pairs):
    s=open(d+f,encoding='utf-8',newline='').read(); crlf='\r\n' in s; s=s.replace('\r\n','\n')
    for a,b in pairs:
        assert s.count(a)==1,(f,a,s.count(a)); s=s.replace(a,b)
    if crlf: s=s.replace('\n','\r\n')
    open(d+f,'w',encoding='utf-8',newline='').write(s)
ed('test/unit.cpp',[('#include "driver.h"','#include "dongle.h"\n#include "driver.h"'),
('static void pureTests() {\n','''static void pureTests() {
  printf("audio link mode replies\\n");
  {
    const uint8_t good[8] = {0x34, 0xFF, 1, 3, 1, 2, 2}, own[8] = {0x34, 0xFC, 1, 3, 1, 2, 2}, other[8] = {0x34, 0xFF, 2, 3, 1, 2, 2},
                  range[8] = {0x34, 0xFF, 1, 3, 3, 1, 1}, brief[8] = {0x34, 0xFF, 1, 1, 1};
    const auto m = dongle::parseMode(good, 8);
    check(m && m->mode == LinkMode::Gaming && m->transport == 2, "a mode reply is read");
    check(!dongle::parseMode(own, 8) && !dongle::parseMode(other, 8), "unrelated messages are ignored");
    check(!dongle::parseMode(range, 8) && !dongle::parseMode(brief, 8) && !dongle::parseMode(good, 5), "invalid replies are rejected");
  }
''')])
ed('README.md',[('## Latency\n','''### Audio link mode

The control panel can switch the dongle between Standard, Gaming and Broadcast, so the Sennheiser app is not needed for that. The panel shows the mode the dongle reports, and OK applies a change. The dongle's current transport (Bluetooth Classic or LE Audio) is kept. Switching can interrupt the sound, and in Broadcast only headphones that have joined the broadcast can hear it.

The command is not documented by Sennheiser. It comes from [btd700-tray](https://github.com/phatnguyen-v1/btd700-tray) (MIT, see `THIRD-PARTY-NOTICES.txt`) and a firmware update could break it. **Not yet tested with this driver.**

## Latency
''')])
