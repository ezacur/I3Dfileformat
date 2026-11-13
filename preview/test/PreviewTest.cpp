// PreviewTest.exe -- prueba el panel de vista previa de I3DShell.dll SIN registrarlo: una ventana
// hace de Explorador, carga el IPreviewHandler por DllGetClassObject, le da el fichero como IStream
// y sigue un guion. Para capturas y pruebas, como el --script del explorador.
//
//   PreviewTest.exe I3DShell.dll FICHERO GUION
//
// Guion, una orden por linea: wait MS | click X Y | dblclick X Y | drag L|M|R X Y DX DY | wheel D X Y |
// key UP|DOWN|LEFT|RIGHT|SPACE|I|ESC|HOME|END | size W H | shot FICHERO.png | quit
// (X Y en pixeles del panel)
#define NOMINMAX
#include <windows.h>
#include <shlwapi.h>
#include <shobjidl.h>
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
#include <fstream>
#include <sstream>
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

static const CLSID CLSID_I3DPreview = { 0x13f6772f, 0xf802, 0x424a, { 0xa4, 0x98, 0x76, 0xe5, 0xc6, 0x99, 0x3f, 0xd6 } };

static void Pump(int ms)
{
    const DWORD end = GetTickCount() + (DWORD)ms;
    do
    {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        Sleep(10);
    } while ((int)(end - GetTickCount()) > 0);
}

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

static void Shot(HWND w, const std::wstring &file)
{
    RECT r; GetClientRect(w, &r);
    HDC sdc = GetDC(w);
    HDC mem = CreateCompatibleDC(sdc);
    HBITMAP b = CreateCompatibleBitmap(sdc, r.right, r.bottom);
    HGDIOBJ old = SelectObject(mem, b);
    PrintWindow(w, mem, PW_CLIENTONLY | 2 /* PW_RENDERFULLCONTENT */);
    SelectObject(mem, old);
    SavePng(b, file);
    DeleteObject(b); DeleteDC(mem); ReleaseDC(w, sdc);
}

int wmain(int argc, wchar_t **argv)
{
    if (argc < 4) { fwprintf(stderr, L"usage: PreviewTest I3DShell.dll FILE SCRIPT\n"); return 2; }
    {   // SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2), buscada al ejecutar: el SDK 8.1 no la declara
        using F = BOOL(WINAPI *)(HANDLE);
        if (auto f = (F)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")) f((HANDLE)-4);
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput gi; ULONG_PTR tok;
    Gdiplus::GdiplusStartup(&tok, &gi, nullptr);
    HMODULE dll = LoadLibraryExW(argv[1], nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!dll) { fwprintf(stderr, L"cannot load %s\n", argv[1]); return 1; }
    auto get = (HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void **))GetProcAddress(dll, "DllGetClassObject");
    IClassFactory *cf = nullptr;
    if (!get || FAILED(get(CLSID_I3DPreview, IID_IClassFactory, (void **)&cf))) { fwprintf(stderr, L"no class factory\n"); return 1; }

    WNDCLASSW wc = {};
    wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"PreviewTestHost";
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassW(&wc);
    HWND host = CreateWindowExW(0, wc.lpszClassName, L"PreviewTest", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 900, 760, nullptr, nullptr, wc.hInstance, nullptr);
    Pump(50);

    IPreviewHandler *ph = nullptr; IInitializeWithStream *iw = nullptr; IStream *st = nullptr; IOleWindow *ow = nullptr;
    HRESULT hr = cf->CreateInstance(nullptr, IID_IPreviewHandler, (void **)&ph);
    if (SUCCEEDED(hr)) hr = ph->QueryInterface(IID_IInitializeWithStream, (void **)&iw);
    if (SUCCEEDED(hr)) hr = SHCreateStreamOnFileEx(argv[2], STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &st);
    if (SUCCEEDED(hr)) hr = iw->Initialize(st, STGM_READ);
    RECT rc; GetClientRect(host, &rc);
    if (SUCCEEDED(hr)) hr = ph->SetWindow(host, &rc);
    if (SUCCEEDED(hr)) hr = ph->DoPreview();
    if (FAILED(hr)) { fwprintf(stderr, L"preview failed: 0x%08X\n", (unsigned)hr); return 1; }
    HWND child = nullptr;
    if (SUCCEEDED(ph->QueryInterface(IID_IOleWindow, (void **)&ow))) ow->GetWindow(&child);
    Pump(100);

    std::wifstream in(argv[3]);
    std::wstring line;
    while (std::getline(in, line))
    {
        std::wistringstream s(line);
        std::wstring cmd; s >> cmd;
        if (cmd.empty() || cmd[0] == L'#') continue;
        int x = 0, y = 0, dx = 0, dy = 0;
        if (cmd == L"wait") { s >> x; Pump(x); }
        else if (cmd == L"click" || cmd == L"dblclick")
        {
            s >> x >> y;
            LPARAM p = MAKELPARAM(x, y);
            SendMessageW(child, WM_LBUTTONDOWN, MK_LBUTTON, p);
            SendMessageW(child, WM_LBUTTONUP, 0, p);
            if (cmd == L"dblclick") { SendMessageW(child, WM_LBUTTONDBLCLK, MK_LBUTTON, p); SendMessageW(child, WM_LBUTTONUP, 0, p); }
            Pump(50);
        }
        else if (cmd == L"drag")
        {
            std::wstring btn; s >> btn >> x >> y >> dx >> dy;
            UINT down = btn == L"L" ? WM_LBUTTONDOWN : btn == L"M" ? WM_MBUTTONDOWN : WM_RBUTTONDOWN;
            WPARAM mk = btn == L"L" ? MK_LBUTTON : btn == L"M" ? MK_MBUTTON : MK_RBUTTON;
            SendMessageW(child, down, mk, MAKELPARAM(x, y));
            for (int q = 1; q <= 8; q++) SendMessageW(child, WM_MOUSEMOVE, mk, MAKELPARAM(x + dx * q / 8, y + dy * q / 8));
            SendMessageW(child, down + 1, 0, MAKELPARAM(x + dx, y + dy));
            Pump(50);
        }
        else if (cmd == L"wheel")
        {
            s >> dx >> x >> y;
            POINT p = { x, y }; ClientToScreen(child, &p);
            for (int q = 0; q < std::abs(dx); q++) SendMessageW(child, WM_MOUSEWHEEL, MAKEWPARAM(0, dx > 0 ? WHEEL_DELTA : -WHEEL_DELTA), MAKELPARAM(p.x, p.y));
            Pump(50);
        }
        else if (cmd == L"key")
        {
            std::wstring k; s >> k;
            WPARAM vk = k == L"UP" ? VK_UP : k == L"DOWN" ? VK_DOWN : k == L"LEFT" ? VK_LEFT : k == L"RIGHT" ? VK_RIGHT : k == L"SPACE" ? VK_SPACE :
                        k == L"ESC" ? VK_ESCAPE : k == L"HOME" ? VK_HOME : k == L"END" ? VK_END : (WPARAM)k[0];
            SendMessageW(child, WM_KEYDOWN, vk, 0);
            Pump(50);
        }
        else if (cmd == L"size")
        {
            s >> x >> y;
            SetWindowPos(host, nullptr, 0, 0, x, y, SWP_NOMOVE | SWP_NOZORDER);
            GetClientRect(host, &rc); ph->SetRect(&rc);
            Pump(100);
        }
        else if (cmd == L"shot") { std::wstring f; std::getline(s >> std::ws, f); Pump(100); Shot(host, f); }
        else if (cmd == L"quit") break;
    }
    ph->Unload();
    if (ow) ow->Release();
    if (st) st->Release();
    if (iw) iw->Release();
    ph->Release();
    cf->Release();
    DestroyWindow(host);
    Gdiplus::GdiplusShutdown(tok);
    wprintf(L"done\n");
    return 0;
}
