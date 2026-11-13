// ThumbTest.exe -- prueba I3DShell.dll SIN registrarla: la carga, crea su IThumbnailProvider por
// DllGetClassObject, le da cada fichero como IStream (lo que hace Windows) y pide la miniatura.
//
//   ThumbTest.exe I3DShell.dll SALIDA TAMANO fichero|carpeta...
//
// SALIDA: una carpeta donde dejar <nombre>.png de cada una, o - para no guardar nada ni escribir
// ningun nombre (con datos reales: solo cuentas y tiempos).
#define NOMINMAX
#include <windows.h>
#include <shlwapi.h>
#include <thumbcache.h>
// sin las macros min/max (NOMINMAX), las cabeceras de GDI+ de algunos SDK (el 8.1) no compilan:
// las macros, solo mientras se leen
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#include <gdiplus.h>
#undef min
#undef max
#include <cstdio>
#include <string>
#include <vector>
#include <chrono>
#include <filesystem>
#include <algorithm>
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "gdi32.lib")

static const CLSID CLSID_I3DThumbnails = { 0xc0cdabd6, 0x93cd, 0x40fb, { 0xa7, 0xf0, 0xf9, 0xd3, 0xc6, 0xea, 0x96, 0xba } };
namespace fs = std::filesystem;

static bool SavePng(HBITMAP b, const std::wstring &file)
{
    CLSID png = {};
    UINT n = 0, sz = 0;
    Gdiplus::GetImageEncodersSize(&n, &sz);
    std::vector<BYTE> buf(sz);
    auto *enc = (Gdiplus::ImageCodecInfo *)buf.data();
    Gdiplus::GetImageEncoders(n, sz, enc);
    for (UINT q = 0; q < n; q++) if (wcscmp(enc[q].MimeType, L"image/png") == 0) png = enc[q].Clsid;
    Gdiplus::Bitmap bm(b, nullptr);
    return bm.Save(file.c_str(), &png, nullptr) == Gdiplus::Ok;
}

int wmain(int argc, wchar_t **argv)
{
    if (argc < 5) { fwprintf(stderr, L"usage: ThumbTest I3DShell.dll OUTDIR|- SIZE file|folder...\n"); return 2; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput gi; ULONG_PTR tok;
    Gdiplus::GdiplusStartup(&tok, &gi, nullptr);
    HMODULE dll = LoadLibraryExW(argv[1], nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!dll) { fwprintf(stderr, L"cannot load %s\n", argv[1]); return 1; }
    auto get = (HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void **))GetProcAddress(dll, "DllGetClassObject");
    IClassFactory *cf = nullptr;
    if (!get || FAILED(get(CLSID_I3DThumbnails, IID_IClassFactory, (void **)&cf))) { fwprintf(stderr, L"no class factory\n"); return 1; }
    const std::wstring out = argv[2];
    const UINT cx = (UINT)_wtoi(argv[3]);
    std::vector<fs::path> files;
    for (int a = 4; a < argc; a++)
    {
        fs::path p = argv[a];
        std::error_code ec;
        if (fs::is_directory(p, ec))
        {
            for (auto &e : fs::recursive_directory_iterator(p, fs::directory_options::skip_permission_denied, ec))
            {
                auto x = e.path().extension().wstring();
                std::transform(x.begin(), x.end(), x.begin(), ::towlower);
                if (e.is_regular_file(ec) && (x == L".i3d" || x == L".mi3d")) files.push_back(e.path());
            }
        }
        else files.push_back(p);
    }
    std::sort(files.begin(), files.end());
    int ok = 0, fail = 0; double total = 0, worst = 0;
    for (auto &f : files)
    {
        IThumbnailProvider *tp = nullptr; IInitializeWithStream *iw = nullptr; IStream *st = nullptr;
        HRESULT hr = cf->CreateInstance(nullptr, IID_IThumbnailProvider, (void **)&tp);
        if (SUCCEEDED(hr)) hr = tp->QueryInterface(IID_IInitializeWithStream, (void **)&iw);
        if (SUCCEEDED(hr)) hr = SHCreateStreamOnFileEx(f.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &st);
        if (SUCCEEDED(hr)) hr = iw->Initialize(st, STGM_READ);
        HBITMAP b = nullptr; WTS_ALPHATYPE at;
        auto t0 = std::chrono::steady_clock::now();
        if (SUCCEEDED(hr)) hr = tp->GetThumbnail(cx, &b, &at);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        total += ms; worst = std::max(worst, ms);
        if (SUCCEEDED(hr) && b)
        {
            ok++;
            BITMAP bm; GetObject(b, sizeof(bm), &bm);
            if (out != L"-")
            {
                std::wstring png = (fs::path(out) / (f.filename().wstring() + L".png")).wstring();
                SavePng(b, png);
                wprintf(L"ok    %-50s %4dx%-4d %7.1f ms\n", f.filename().c_str(), bm.bmWidth, bm.bmHeight, ms);
            }
        }
        else
        {
            fail++;
            if (out != L"-") wprintf(L"FAIL  %-50s hr 0x%08X\n", f.filename().c_str(), (unsigned)hr);
        }
        if (b) DeleteObject(b);
        if (st) st->Release();
        if (iw) iw->Release();
        if (tp) tp->Release();
    }
    wprintf(L"%d files: %d ok, %d without a thumbnail; %.1f ms mean, %.1f ms the slowest\n", (int)files.size(), ok, fail, files.empty() ? 0 : total / files.size(), worst);
    cf->Release();
    Gdiplus::GdiplusShutdown(tok);
    return 0;
}
