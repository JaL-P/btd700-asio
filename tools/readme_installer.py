import sys
p=sys.argv[1]; s=open(p,encoding='utf-8').read()
def rep(a,b):
    global s
    assert s.count(a)==1,a; s=s.replace(a,b)
i=s.index("1. Open PowerShell as administrator"); j=s.index("## Before you use it")
s=s[:i]+"""1. Close programs that use the driver, then run `BTD700-ASIO-Setup-<version>.exe`. It installs to `C:\\Program Files\\BTD700ASIO` and registers the driver.
2. Restart your audio program and choose **BTD 700 ASIO**. In Voicemeeter, pick it as hardware output A1 and leave "Buffering ASIO" on the default.

To remove it, close programs that use it and uninstall **BTD 700 ASIO** from Windows Settings > Apps. Settings and logs are kept.

The installer is not code-signed, so Windows may show an "unknown publisher" or SmartScreen warning.

For development, `install.ps1` and `uninstall.ps1` in the source folder do the same from an elevated PowerShell. Use one method or the other: `uninstall.ps1` does not remove the Windows Settings entry.

"""+s[j:]
rep("The ASIO SDK is expected in","""To build the installer (Inno Setup 6.3 or later), which is written to `dist`:

```
"C:\\Program Files (x86)\\Inno Setup 6\\ISCC.exe" installer\\btd700-asio.iss
```

The ASIO SDK is expected in""")
rep("Not tested: Voicemeeter or any other real host, installation, unplugging","The driver has also been used in Voicemeeter Potato as output A1 at 48 kHz, 144 samples, with clean sound reported by the user.\n\nNot tested: other hosts, long sessions, the Setup program and uninstalling, unplugging")
rep("(simulated only), sound quality, and whether","(simulated only), and whether")
open(p,'w',encoding='utf-8',newline='\n').write(s)
