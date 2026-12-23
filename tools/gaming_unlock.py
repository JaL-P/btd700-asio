import sys
d=sys.argv[1]+'/'; out={}
def ed(f,pairs):
    s=open(d+f,encoding='utf-8',newline='').read(); crlf='\r\n' in s; s=s.replace('\r\n','\n')
    for a,b in pairs:
        assert s.count(a)==1,(f,a,s.count(a)); s=s.replace(a,b)
    out[f]=s.replace('\n','\r\n') if crlf else s
ed('src/panel.cpp',[
('// Transport and codec can be chosen only in Standard mode, and the codec list is valid only for the current link.','// Transport and codec can be chosen in Standard and Gaming. The codec list is valid only for the current link.'),
('  const bool standard = on && chosenMode(h) == LinkMode::Standard;\n','''  const auto mode = chosenMode(h);
  const bool choice = on && mode && *mode != LinkMode::Broadcast;
  const auto filled = [h](int id) { return SendDlgItemMessageW(h, id, CB_GETCOUNT, 0, 0) > 0; };
'''),
('standard && p.info->transports);','choice && filled(IDC_TRANSPORT));'),
('standard && p.info->codecs && p.info->link.mode == LinkMode::Standard &&','choice && filled(IDC_CODEC) && p.info->link.mode == *mode &&'),
('Transport and codec can be changed in Standard mode. Broadcast is heard only by headphones that joined it.','The lists show what the dongle offers in the current mode. Broadcast is heard only by headphones that joined it.')])
ed('src/panel.rc',[('FILEVERSION 1,0,0,0\nPRODUCTVERSION 1,0,0,0','FILEVERSION 1,0,1,0\nPRODUCTVERSION 1,0,1,0'),
('"FileVersion", "1.0.0.0"','"FileVersion", "1.0.1.0"'),('"ProductVersion", "1.0.0.0"','"ProductVersion", "1.0.1.0"')])
ed('README.md',[('In Standard mode it can also change','In Standard and Gaming modes it can also change')])
ed('CHANGELOG.md',[('## 1.0.0 (2026-12-22)','## 1.0.1 (2026-12-22)\n\n- Transport and codec are no longer greyed out in Gaming mode. The lists show what the dongle offers there.\n\n## 1.0.0 (2026-12-22)')])
for f,s in out.items(): open(d+f,'w',encoding='utf-8',newline='').write(s)
