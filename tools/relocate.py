import sys
d=sys.argv[1]
def ed(f,pairs):
    s=open(d+'/'+f,encoding='utf-8',newline='').read()
    for a,b in pairs:
        assert a in s,(f,a); s=s.replace(a,b)
    open(d+'/'+f,'w',encoding='utf-8',newline='').write(s)
ed('CMakeLists.txt',[('/../thirdparty/asiosdk','/thirdparty/asiosdk')])
ed('README.md',[('`..\\thirdparty\\asiosdk\\ASIOSDK`','`thirdparty\\asiosdk\\ASIOSDK`'),
 ('they are not copied into this project.','the SDK is kept unmodified in `thirdparty`, under its own licence.')])
ed('DESIGN.md',[('`..` is the scratch root holding `probe/` and `thirdparty/`.','`probe/` holds the measurement tools and results, `thirdparty/` the ASIO SDK.'),
 ('../thirdparty/','thirdparty/')])
s=open(d+'/DESIGN.md',encoding='utf-8',newline='').read()
if '../probe/' in s: open(d+'/DESIGN.md','w',encoding='utf-8',newline='').write(s.replace('../probe/','probe/'))
open(d+'/.gitignore','w',newline='\n').write('build/\ndist/\nthirdparty/\nprobe/*.exe\nprobe/*.obj\n')
