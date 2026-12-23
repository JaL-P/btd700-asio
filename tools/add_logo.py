import sys
d=sys.argv[1]+'/'; out={}
def ed(f,pairs):
    s=open(d+f,encoding='utf-8',newline='').read(); crlf='\r\n' in s; s=s.replace('\r\n','\n')
    for a,b in pairs:
        assert s.count(a)==1,(f,a,s.count(a)); s=s.replace(a,b)
    out[f]=s.replace('\n','\r\n') if crlf else s
ed('src/resource.h',[('#define IDC_IN_LOG 1033\n','#define IDC_IN_LOG 1033\n#define IDC_LOGO 1034\n#define IDR_ASIO_LOGO 120\n')])
ed('src/panel.rc',[
('IDD_PANEL DIALOGEX','// Official artwork from the ASIO SDK. Its guidelines do not allow changing it.\nIDR_ASIO_LOGO RCDATA "../thirdparty/asiosdk/ASIOSDK/Steinberg ASIO Logo Artwork/ASIO-compatible-logo-Steinberg-TM-BW.png"\n\nIDD_PANEL DIALOGEX'),
('  LTEXT "BTD 700 ASIO", -1, 14, 14, 250, 10\n  LTEXT "", IDC_VERSION, 14, 26, 250, 10\n','  LTEXT L"BTD 700 ASIO\\x00AE", -1, 14, 14, 160, 10\n  LTEXT "", IDC_VERSION, 14, 26, 160, 10\n  CONTROL "", IDC_LOGO, "Static", SS_BITMAP, 184, 10, 80, 72\n'),
('Sennheiser.", -1, 14, 46, 250, 20','Sennheiser.", -1, 14, 46, 160, 40'),
('th4656/btd700.", -1, 14, 74, 250, 20','th4656/btd700.", -1, 14, 96, 250, 20'),
('  LTEXT "ASIO is a trademark and software of Steinberg Media Technologies GmbH.", -1, 14, 102, 250, 20','  LTEXT "ASIO is a registered trademark of Steinberg Media Technologies GmbH.", -1, 14, 124, 250, 20')])
ed('src/panel.cpp',[
('#include <uxtheme.h>\n','#include <uxtheme.h>\n#include <wincodec.h>\n#include <wrl/client.h>\n'),
('void fillAbout(HWND h) {\n','''// The logo scaled to fit w x h, keeping its proportions. Null on failure; the caller owns the bitmap.
HBITMAP loadLogo(int w, int h) {
  using Microsoft::WRL::ComPtr;
  const HRSRC r = FindResourceW(thisModule(), MAKEINTRESOURCEW(IDR_ASIO_LOGO), RT_RCDATA);
  const HGLOBAL g = r ? LoadResource(thisModule(), r) : nullptr;
  if (!g || w <= 0 || h <= 0) return nullptr;
  ComPtr<IWICImagingFactory> f;
  ComPtr<IWICStream> st;
  ComPtr<IWICBitmapDecoder> dec;
  ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICFormatConverter> rgb;
  ComPtr<IWICBitmapScaler> scaled;
  UINT iw = 0, ih = 0;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) || FAILED(f->CreateStream(&st)) ||
      FAILED(st->InitializeFromMemory((BYTE*)LockResource(g), SizeofResource(thisModule(), r))) ||
      FAILED(f->CreateDecoderFromStream(st.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &dec)) || FAILED(dec->GetFrame(0, &frame)) ||
      FAILED(f->CreateFormatConverter(&rgb)) ||
      FAILED(rgb->Initialize(frame.Get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
      FAILED(rgb->GetSize(&iw, &ih)) || !iw || !ih)
    return nullptr;
  const double k = (std::min)((double)w / iw, (double)h / ih);
  const int sw = (std::max)(1, (int)(iw * k)), sh = (std::max)(1, (int)(ih * k));
  if (FAILED(f->CreateBitmapScaler(&scaled)) || FAILED(scaled->Initialize(rgb.Get(), sw, sh, WICBitmapInterpolationModeFant))) return nullptr;
  BITMAPINFO bi{};
  bi.bmiHeader = {sizeof(BITMAPINFOHEADER), sw, -sh, 1, 24, BI_RGB};
  void* bits = nullptr;
  const HBITMAP b = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  const UINT stride = (UINT)(sw * 3 + 3) & ~3u;
  if (b && FAILED(scaled->CopyPixels(nullptr, stride, stride * sh, (BYTE*)bits))) {
    DeleteObject(b);
    return nullptr;
  }
  return b;
}

void fillAbout(HWND h) {
'''),
('  HWND page[kPages] = {};\n','  HWND page[kPages] = {};\n  HBITMAP logo = nullptr;\n'),
('    if (cancel) CloseHandle(cancel);\n','    if (cancel) CloseHandle(cancel);\n    if (logo) DeleteObject(logo);\n'),
('      fillAbout(p.page[kAbout]);\n','''      fillAbout(p.page[kAbout]);
      const HWND logo = GetDlgItem(p.page[kAbout], IDC_LOGO);
      RECT lr{};
      GetClientRect(logo, &lr);
      p.logo = loadLogo(lr.right, lr.bottom);
      if (p.logo) SendMessageW(logo, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)p.logo);
      else logf(LogLevel::Error, "the ASIO logo could not be loaded");
''')])
s=out['src/panel.cpp']
if '#include <algorithm>' not in s:
    nl='\r\n' if '\r\n' in s else '\n'
    out['src/panel.cpp']=s.replace('#include <cstdio>'+nl,'#include <algorithm>'+nl+'#include <cstdio>'+nl,1)
ed('CMakeLists.txt',[('comctl32 uxtheme version','comctl32 uxtheme version windowscodecs')])
ed('README.md',[('ASIO is a trademark of Steinberg Media Technologies GmbH.','ASIO is a registered trademark of Steinberg Media Technologies GmbH. The ASIO Compatible logo in the About tab is the unmodified artwork from the SDK, which has its own usage guidelines.')])
ed('CHANGELOG.md',[('- The control panel has four tabs: Status, Settings, Info and About.\n','- The control panel has four tabs: Status, Settings, Info and About.\n- The official ASIO Compatible logo in the About tab.\n')])
for f,t in out.items(): open(d+f,'w',encoding='utf-8',newline='').write(t)
