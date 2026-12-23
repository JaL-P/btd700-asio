import sys
d=sys.argv[1]+'/'; out={}
def ed(f,pairs):
    s=open(d+f,encoding='utf-8',newline='').read(); crlf='\r\n' in s; s=s.replace('\r\n','\n')
    for a,b in pairs:
        assert s.count(a)==1,(f,a,s.count(a)); s=s.replace(a,b)
    out[f]=s.replace('\n','\r\n') if crlf else s
ed('src/dongle.h',[
('struct LinkState { LinkMode mode; uint8_t transport; };  // transport: 1 = Bluetooth Classic, 2 = LE Audio',
 '// transport is the setting: 1 = Bluetooth Classic, 2 = LE Audio, 3 = either. connected is the one in use, 0 = none.\nstruct LinkState { LinkMode mode; uint8_t transport; uint8_t connected = 0; };'),
('return LinkState{(LinkMode)r[4], r[5]};','return LinkState{(LinkMode)r[4], r[5], (uint8_t)(r[3] >= 3 ? r[6] : 0)};')])
ed('src/panel.cpp',[
('    if ((i.transports & 1) || i.link.transport == 1)','''    if (i.transports == 3 || i.link.transport == 3)
      addItem(t, i.link.connected == 1 ? L"Automatic (now Bluetooth Classic)" : i.link.connected == 2 ? L"Automatic (now LE Audio)" : L"Automatic",
              3, i.link.transport == 3);
    if ((i.transports & 1) || i.link.transport == 1)''')])
ed('src/panel.rc',[('FILEVERSION 1,3,0,0\nPRODUCTVERSION 1,3,0,0','FILEVERSION 1,3,1,0\nPRODUCTVERSION 1,3,1,0'),
('"FileVersion", "1.3.0.0"','"FileVersion", "1.3.1.0"'),('"ProductVersion", "1.3.0.0"','"ProductVersion", "1.3.1.0"')])
ed('test/unit.cpp',[('"a mode reply is read");','''"a mode reply is read");
    const uint8_t dual[8] = {0x34, 0xFF, 1, 3, 0, 3, 1}, shortReply[8] = {0x34, 0xFF, 1, 2, 0, 3, 1};
    const auto du = dongle::parseMode(dual, 8), sh = dongle::parseMode(shortReply, 8);
    check(du && du->transport == 3 && du->connected == 1 && sh && sh->connected == 0, "the transport setting and the one in use are separate");''')])
ed('README.md',[
('"Audio quality" is what the dongle reports; whether that describes the USB input or the Bluetooth link is not known. **Transport, codec and audio quality are not yet tested on the real dongle.**',
 '"Automatic" transport means the dongle may use either. "Audio quality" is what the dongle reports. With 96 kHz input and a Momentum 4 on aptX Adaptive it showed 48 kHz in Gaming and 96 kHz in Standard, so it appears to describe the Bluetooth link. **Changing transport or codec is not yet tested on the real dongle.**')])
for f,s in out.items(): open(d+f,'w',encoding='utf-8',newline='').write(s)
