// I3DShell.dll -- las MINIATURAS de .i3d y .mi3d en el Explorador de Windows (IThumbnailProvider),
// y su PANEL DE VISTA PREVIA (IPreviewHandler, en Preview.cpp). Este fichero: las miniaturas, lo
// que comparten (Shell.h), las fabricas COM y el registro.
//
// El nucleo del lector (cpp/i3d.cpp) va compilado DENTRO: una sola logica del formato y ninguna
// DLL mas que buscar. Windows corre las miniaturas en un proceso aislado (dllhost.exe) y les da
// solo un IStream, no la ruta: el lector lee de el por un i3d::Source, sin cargar el fichero (un
// .mi3d puede pasar de 900 MB): la cabecera y el bloque del thumbnail, nada mas.
//
//   .i3d    su thumbnail (SPEC 7), el primer frame; sin thumbnail, el corte central del primer
//           instante (2.o-98.o percentil) si ocupa poco; y abajo una franja del color de su plano
//   .mi3d   un mosaico de hasta 4 miembros (de los 64 primeros, los de mas imagenes, en su
//           orden), cada uno con su franja, y el numero de stacks en una esquina
//
// Los planos (AX COR SAG; si no, la vista cardiaca mas cercana sa hla vla lvot) como
// slicePlaneName de DICOMstack, y sus colores, los del explorador (csharp/I3DExplorer/Planes.cs).
//
// Se registra por usuario, sin administrador: regsvr32 I3DShell.dll (Install.cmd), y se quita con
// regsvr32 /u (Uninstall.cmd). Todo error termina en E_FAIL (Windows pone el icono generico),
// nunca en una excepcion fuera de la DLL.
#include "Shell.h"
#include "PlaneClouds.h"

#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(linker, "/EXPORT:DllGetClassObject,PRIVATE")
#pragma comment(linker, "/EXPORT:DllCanUnloadNow,PRIVATE")
#pragma comment(linker, "/EXPORT:DllRegisterServer,PRIVATE")
#pragma comment(linker, "/EXPORT:DllUnregisterServer,PRIVATE")

static const wchar_t *CLSID_TEXT = L"{C0CDABD6-93CD-40FB-A7F0-F9D3C6EA96BA}";
static const wchar_t *PREVIEW_TEXT = L"{13F6772F-F802-424A-A498-76E5C6993FD6}";
static const wchar_t *PREVIEW_SHELLEX = L"ShellEx\\{8895b1c6-b41f-4c1c-a562-0d564250836f}";   // IPreviewHandler
static const wchar_t *PREVHOST_APPID = L"{6d2b5079-2f0b-48dd-ab7f-97cec514d30b}";             // prevhost.exe
static const wchar_t *THUMB_SHELLEX = L"ShellEx\\{e357fccd-a995-4576-b01f-234630154e96}";   // IThumbnailProvider

HMODULE g_module = nullptr;
LONG g_locks = 0;

// ====================================================================== una imagen y su plano
COLORREF PlaneColor(const std::string &n)
{
    if (n == "AX") return RGB(31, 119, 180);
    if (n == "COR") return RGB(44, 160, 44);
    if (n == "SAG") return RGB(240, 120, 0);
    if (n == "sa") return RGB(148, 80, 200);
    if (n == "hla") return RGB(0, 160, 170);
    if (n == "vla") return RGB(215, 70, 160);
    if (n == "lvot") return RGB(150, 110, 40);
    return RGB(128, 128, 128);
}

// el angulo entre dos normales, sin signo (d2normal de DICOMstack)
static double D2(const double a[3], const double b[3])
{
    double d1 = 0, d2 = 0;
    for (int q = 0; q < 3; q++) { d1 += (a[q] - b[q]) * (a[q] - b[q]); d2 += (a[q] + b[q]) * (a[q] + b[q]); }
    return 2 * std::min(std::asin(std::min(1.0, std::sqrt(d1) / 2)), std::asin(std::min(1.0, std::sqrt(d2) / 2)));
}

template <size_t N>
static double Nearest(const double n[3], const double (&cloud)[N][2])
{
    double best = 1e9;
    for (size_t i = 0; i < N; i++)
    {
        const double e = cloud[i][0], a = cloud[i][1];
        const double v[3] = { std::cos(e) * std::cos(a), std::cos(e) * std::sin(a), std::sin(e) };
        best = std::min(best, D2(n, v));
    }
    return best;
}

// slicePlaneName de DICOMstack, sobre la normal de las columnas i, j del transform
std::string PlaneName(const std::array<double, 16> &A)
{
    const double u[3] = { A[0], A[4], A[8] }, v[3] = { A[1], A[5], A[9] };
    double n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
    const double L = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(L > 0) || !std::isfinite(L)) return "unk";
    for (double &x : n) x /= L;
    const double z[3] = { 0, 0, 1 }, y[3] = { 0, 1, 0 }, x[3] = { 1, 0, 0 };
    // 0,02 rad = 1,15 grados, el umbral de slicePlaneName (2026-12-28, ZE102; era 1e-3). El mismo
    // en csharp/I3DExplorer/Planes.cs
    const double ANG = 0.02;
    if (D2(n, z) < ANG) return "AX";
    if (D2(n, y) < ANG) return "COR";
    if (D2(n, x) < ANG) return "SAG";
    const double d[4] = { Nearest(n, CloudHLA), Nearest(n, CloudVLA), Nearest(n, CloudLVOT), Nearest(n, CloudSA) };
    static const char *names[4] = { "hla", "vla", "lvot", "sa" };
    return names[std::min_element(d, d + 4) - d];
}

bool ToFloat(const uint8_t *p, i3d::Type t, size_t n, float *o)
{
    for (size_t q = 0; q < n; q++)
    {
        double x = 0;
        switch (t)
        {
        case i3d::Type::int8: x = ((const int8_t *)p)[q]; break;
        case i3d::Type::uint8:
        case i3d::Type::logical: x = p[q]; break;       // bytes 0/1 (2026-12-28, ZC107: salia negro)
        case i3d::Type::int16: x = ((const int16_t *)p)[q]; break;
        case i3d::Type::uint16: x = ((const uint16_t *)p)[q]; break;
        case i3d::Type::int32: x = ((const int32_t *)p)[q]; break;
        case i3d::Type::uint32: x = ((const uint32_t *)p)[q]; break;
        case i3d::Type::int64: x = (double)((const int64_t *)p)[q]; break;
        case i3d::Type::uint64: x = (double)((const uint64_t *)p)[q]; break;
        case i3d::Type::single: x = ((const float *)p)[q]; break;
        case i3d::Type::double_: x = ((const double *)p)[q]; break;
        default: return false;                          // un tipo nuevo: sin imagen, no una imagen a cero
        }
        o[q] = std::isfinite(x) ? (float)x : 0.0f;
    }
    return true;
}

void Percentiles(const float *v, size_t n, float &lo, float &hi)
{
    lo = 0; hi = 1;
    if (n == 0) return;
    const size_t step = std::max<size_t>(1, n / 200000);
    std::vector<float> s;
    s.reserve(n / step + 1);
    for (size_t q = 0; q < n; q += step) s.push_back(v[q]);
    const size_t a = (size_t)(0.02 * (s.size() - 1)), b = (size_t)(0.98 * (s.size() - 1));
    std::nth_element(s.begin(), s.begin() + a, s.end()); lo = s[a];
    std::nth_element(s.begin(), s.begin() + b, s.end()); hi = s[b];
    if (hi <= lo) { lo = *std::min_element(s.begin(), s.end()); hi = *std::max_element(s.begin(), s.end()); }
    if (hi <= lo) hi = lo + 1;
}

static const int64_t MAX_THUMB = 64LL << 20;     // bytes de un thumbnail que se aceptan
                                                 // y del primer instante, si no lo hay: MAX_FRAME (Shell.h)

// el thumbnail del fichero (su primer frame), o el corte central del primer instante
bool ImageOf(const i3d::File &f, Image &im)
{
    const auto &sh = f.data_shape();
    im.frames = (sh.size() > 2 ? sh[2] : 1) * (sh.size() > 3 ? sh[3] : 1);
    im.planeName = PlaneName(f.transform());
    im.plane = PlaneColor(im.planeName);
    if (f.has_thumbnail())
    {
        const i3d::Descriptor d = f.thumbnail_descriptor();         // forma y tamano ya validados
        int64_t total = 1;
        for (int64_t x : d.shape) total *= x;
        if (d.shape.size() >= 2 && total > 0 && total <= MAX_THUMB)
        {
            const std::vector<uint8_t> t = f.read_thumbnail();
            const int64_t r = d.shape[0], c = d.shape[1], nch = d.shape.size() > 2 ? d.shape[2] : 1;
            if (r > 0 && c > 0 && (nch == 1 || nch == 3) && (int64_t)t.size() >= r * c * nch)
            {
                im.w = (int)c; im.h = (int)r; im.px.resize((size_t)(r * c));
                for (int64_t y = 0; y < r; y++)
                    for (int64_t x = 0; x < c; x++)
                    {
                        uint32_t R, G, B;
                        if (nch == 3) { R = t[y + r * (x + c * 0)]; G = t[y + r * (x + c * 1)]; B = t[y + r * (x + c * 2)]; }
                        else R = G = B = t[y + r * x];
                        im.px[(size_t)(y * c + x)] = 0xFF000000u | (R << 16) | (G << 8) | B;
                    }
                return true;
            }
        }
    }
    // sin thumbnail: el corte central del primer instante, componente 1, si cabe; y si cabe
    // cada bloque que lo corta, que se descomprime ENTERO (2026-12-28, ZC108: 506 MB para un
    // instante de 2 MB en un bloque con los 250)
    if (sh.size() < 2 || (int64_t)f.first_frame_bytes() > MAX_FRAME || f.first_frame_max_block() > (uint64_t)MAX_FRAME) return false;
    const int64_t ni = sh[0], nj = sh[1], nk = sh.size() > 2 ? sh[2] : 1;
    if (ni <= 0 || nj <= 0 || nk <= 0) return false;
    std::vector<uint8_t> raw(f.first_frame_bytes());
    f.read_first_frame(raw.data(), raw.size());
    const int64_t k = nk / 2;
    std::vector<float> v((size_t)(ni * nj));
    if (!ToFloat(raw.data() + (size_t)(ni * nj * k) * i3d::type_size(f.data_type()), f.data_type(), v.size(), v.data())) return false;
    float lo, hi;
    Percentiles(v.data(), v.size(), lo, hi);
    im.w = (int)ni; im.h = (int)nj; im.px.resize(v.size());
    for (size_t q = 0; q < v.size(); q++)
    {
        const uint32_t g = (uint32_t)std::clamp((v[q] - lo) / (hi - lo) * 255.0f, 0.0f, 255.0f);
        im.px[q] = 0xFF000000u | (g << 16) | (g << 8) | g;
    }
    return true;
}

// ====================================================================== el dibujo
// im, encajada en el rectangulo r (sin deformar), y su franja de plano debajo
static void Tile(HDC dc, const Image &im, RECT r)
{
    const int band = std::max(2, (int)((r.bottom - r.top) / 24));
    RECT box = { r.left, r.top, r.right, r.bottom - band };
    const double s = std::min((double)(box.right - box.left) / im.w, (double)(box.bottom - box.top) / im.h);
    const int w = std::max(1, (int)std::lround(im.w * s)), h = std::max(1, (int)std::lround(im.h * s));
    const int x = box.left + (box.right - box.left - w) / 2, y = box.top + (box.bottom - box.top - h) / 2;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = im.w; bi.bmiHeader.biHeight = -im.h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchDIBits(dc, x, y, w, h, 0, 0, im.w, im.h, im.px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    HBRUSH br = CreateSolidBrush(im.plane);
    RECT bar = { x, r.bottom - band, x + w, r.bottom };
    FillRect(dc, &bar, br);
    DeleteObject(br);
}

// el lienzo: una imagen sola (con su proporcion) o un mosaico cuadrado; n > 1: el numero de stacks
static HBITMAP Render(const std::vector<Image> &tiles, int n, UINT cx)
{
    if (tiles.empty() || cx == 0) return nullptr;
    int W = (int)cx, H = (int)cx;
    if (tiles.size() == 1 && n <= 1)       // una sola: su proporcion (mas la franja)
    {
        const double a = (double)tiles[0].w / tiles[0].h;
        if (a >= 1) H = std::max(1, (int)std::lround(cx / a) + (int)cx / 24); else W = std::max(1, (int)std::lround(cx * a));
        H = std::min(H, (int)cx);
    }
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp) return nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ old = SelectObject(dc, bmp);
    RECT all = { 0, 0, W, H };
    HBRUSH bg = CreateSolidBrush(RGB(24, 24, 28));
    FillRect(dc, &all, bg);
    DeleteObject(bg);
    const int m = (int)tiles.size(), cols = m >= 2 ? 2 : 1, rows = m >= 3 ? 2 : 1, gap = std::max(1, W / 64);
    for (int q = 0; q < m; q++)
    {
        const int c = q % cols, r = q / cols;
        RECT t = { c * W / cols + (c ? gap / 2 : 0), r * H / rows + (r ? gap / 2 : 0), (c + 1) * W / cols - (c + 1 < cols ? gap / 2 : 0), (r + 1) * H / rows - (r + 1 < rows ? gap / 2 : 0) };
        if (m == 2) { const int hh = (t.right - t.left); t.top = (H - hh) / 2; t.bottom = t.top + hh; }
        Tile(dc, tiles[q], t);
    }
    if (n > 1 && W >= 48)          // el numero de stacks, abajo a la derecha
    {
        const int fh = std::max(10, W / 7);
        HFONT f = CreateFontW(-fh, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        HGDIOBJ of = SelectObject(dc, f);
        const std::wstring t = std::to_wstring(n);
        SIZE sz; GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
        RECT b = { W - sz.cx - fh / 2 - 2, H - sz.cy - 2, W - 2, H - 2 };
        HBRUSH bb = CreateSolidBrush(RGB(255, 255, 255));
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(60, 60, 60));
        HGDIOBJ ob = SelectObject(dc, bb), op = SelectObject(dc, pen);
        RoundRect(dc, b.left, b.top, b.right, b.bottom, fh / 2, fh / 2);
        SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(bb); DeleteObject(pen);
        SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(20, 20, 20));
        DrawTextW(dc, t.c_str(), (int)t.size(), &b, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, of); DeleteObject(f);
    }
    GdiFlush();
    // GDI deja el alfa en 0: opaco todo
    uint32_t *p = (uint32_t *)bits;
    for (int q = 0; q < W * H; q++) p[q] |= 0xFF000000u;
    SelectObject(dc, old);
    DeleteDC(dc);
    return bmp;
}

// el fichero entero: un .i3d o un .mi3d, por su magia
static HBITMAP Thumbnail(std::shared_ptr<const StreamSource> src, UINT cx)
{
    char magic[4] = {};
    if (src->read(0, magic, 4) != 4) return nullptr;
    std::vector<Image> tiles;
    int n = 1;
    if (!std::memcmp(magic, "MI3D", 4))
    {
        i3d::Container C(src, "stream.mi3d");
        n = 0;
        for (int q = 1; q <= C.count(); q++) n += C.present(q) ? 1 : 0;
        std::vector<std::pair<int, Image>> cand;            // (miembro, imagen) de los 64 primeros
        for (int q = 1; q <= C.count() && cand.size() < 64; q++)
        {
            if (!C.present(q)) continue;
            try
            {
                Image im;
                if (ImageOf(C.open(q), im)) cand.emplace_back(q, std::move(im));
            }
            catch (...) {}                                   // un miembro malo no quita la miniatura
        }
        // los 4 de mas imagenes (un volumen, un cine antes que un localizador), en su orden
        std::vector<size_t> idx(cand.size());
        for (size_t q = 0; q < idx.size(); q++) idx[q] = q;
        std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return cand[a].second.frames > cand[b].second.frames; });
        if (idx.size() > 4) idx.resize(4);
        std::sort(idx.begin(), idx.end());
        for (size_t q : idx) tiles.push_back(std::move(cand[q].second));
    }
    else
    {
        i3d::File f(src, "stream.i3d", {});
        Image im;
        if (ImageOf(f, im)) tiles.push_back(std::move(im));
    }
    return Render(tiles, n, cx);
}

// ====================================================================== COM
class ThumbnailProvider : public IThumbnailProvider, public IInitializeWithStream
{
    LONG refs = 1;
    IStream *stream = nullptr;
public:
    ThumbnailProvider() { InterlockedIncrement(&g_locks); }
    virtual ~ThumbnailProvider() { if (stream) stream->Release(); InterlockedDecrement(&g_locks); }

    IFACEMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == IID_IThumbnailProvider) *ppv = static_cast<IThumbnailProvider *>(this);
        else if (riid == IID_IInitializeWithStream) *ppv = static_cast<IInitializeWithStream *>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs); }
    IFACEMETHODIMP_(ULONG) Release() override { LONG r = InterlockedDecrement(&refs); if (r == 0) delete this; return r; }

    IFACEMETHODIMP Initialize(IStream *s, DWORD) override
    {
        if (!s) return E_INVALIDARG;
        if (stream) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        stream = s; stream->AddRef();
        return S_OK;
    }

    IFACEMETHODIMP GetThumbnail(UINT cx, HBITMAP *phbmp, WTS_ALPHATYPE *alpha) override
    {
        if (!phbmp || !alpha) return E_POINTER;
        *phbmp = nullptr; *alpha = WTSAT_RGB;
        if (!stream) return E_UNEXPECTED;
        try
        {
            auto src = std::make_shared<StreamSource>(stream);
            HBITMAP b = Thumbnail(src, cx);
            if (!b) return E_FAIL;
            *phbmp = b;
            return S_OK;
        }
        catch (...) { return E_FAIL; }
    }
};

class ClassFactory : public IClassFactory
{
    LONG refs = 1;
    bool preview;
public:
    explicit ClassFactory(bool p) : preview(p) {}
    IFACEMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IClassFactory) { *ppv = static_cast<IClassFactory *>(this); AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs); }
    IFACEMETHODIMP_(ULONG) Release() override { LONG r = InterlockedDecrement(&refs); if (r == 0) delete this; return r; }
    IFACEMETHODIMP CreateInstance(IUnknown *outer, REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        if (preview) return CreatePreviewHandler(riid, ppv);
        auto *p = new (std::nothrow) ThumbnailProvider();
        if (!p) return E_OUTOFMEMORY;
        HRESULT hr = p->QueryInterface(riid, ppv);
        p->Release();
        return hr;
    }
    IFACEMETHODIMP LockServer(BOOL lock) override { if (lock) InterlockedIncrement(&g_locks); else InterlockedDecrement(&g_locks); return S_OK; }
};

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (clsid != CLSID_I3DThumbnails && clsid != CLSID_I3DPreview) return CLASS_E_CLASSNOTAVAILABLE;
    auto *f = new (std::nothrow) ClassFactory(clsid == CLSID_I3DPreview);
    if (!f) return E_OUTOFMEMORY;
    HRESULT hr = f->QueryInterface(riid, ppv);
    f->Release();
    return hr;
}

STDAPI DllCanUnloadNow() { return g_locks == 0 ? S_OK : S_FALSE; }

// ---- registro, por usuario (HKCU\Software\Classes): sin administrador
static bool SetKey(const std::wstring &key, const wchar_t *name, const std::wstring &value)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, (L"Software\\Classes\\" + key).c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    LONG r = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}

// las extensiones, y su SystemFileAssociations (por si un programa se las ha quedado)
static const wchar_t *EXTS[] = { L".i3d", L".mi3d" };

STDAPI DllRegisterServer()
{
    wchar_t path[MAX_PATH * 4];
    if (!GetModuleFileNameW(g_module, path, (DWORD)std::size(path))) return E_FAIL;
    const std::wstring c = std::wstring(L"CLSID\\") + CLSID_TEXT;
    bool ok = SetKey(c, nullptr, L"I3D thumbnails") && SetKey(c + L"\\InprocServer32", nullptr, path) && SetKey(c + L"\\InprocServer32", L"ThreadingModel", L"Apartment");
    // el panel: en prevhost.exe (su AppID), a integridad BAJA, la de serie (preview/DESIGN.md)
    const std::wstring pc = std::wstring(L"CLSID\\") + PREVIEW_TEXT;
    ok = ok && SetKey(pc, nullptr, L"I3D preview") && SetKey(pc, L"DisplayName", L"I3D preview") && SetKey(pc, L"AppID", PREVHOST_APPID) &&
         SetKey(pc + L"\\InprocServer32", nullptr, path) && SetKey(pc + L"\\InprocServer32", L"ThreadingModel", L"Apartment");
    {
        HKEY k;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\PreviewHandlers", 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) == ERROR_SUCCESS)
        {
            const wchar_t *name = L"I3D preview";
            RegSetValueExW(k, PREVIEW_TEXT, 0, REG_SZ, (const BYTE *)name, (DWORD)((wcslen(name) + 1) * sizeof(wchar_t)));
            RegCloseKey(k);
        }
    }
    for (const wchar_t *e : EXTS)
    {
        ok = ok && SetKey(std::wstring(e) + L"\\" + PREVIEW_SHELLEX, nullptr, PREVIEW_TEXT);
        ok = ok && SetKey(std::wstring(L"SystemFileAssociations\\") + e + L"\\" + PREVIEW_SHELLEX, nullptr, PREVIEW_TEXT);
        ok = ok && SetKey(std::wstring(e) + L"\\" + THUMB_SHELLEX, nullptr, CLSID_TEXT);
        ok = ok && SetKey(std::wstring(L"SystemFileAssociations\\") + e + L"\\" + THUMB_SHELLEX, nullptr, CLSID_TEXT);
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return ok ? S_OK : E_FAIL;
}

// quita solo lo suyo: las ShellEx que apuntan a este CLSID, y el CLSID
static void DeleteIfOurs(const std::wstring &key, const wchar_t *clsid)
{
    HKEY k;
    const std::wstring full = L"Software\\Classes\\" + key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, full.c_str(), 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    wchar_t v[64] = {}; DWORD n = sizeof(v), type = 0;
    const bool ours = RegQueryValueExW(k, nullptr, nullptr, &type, (BYTE *)v, &n) == ERROR_SUCCESS && type == REG_SZ && _wcsicmp(v, clsid) == 0;
    RegCloseKey(k);
    if (ours) RegDeleteTreeW(HKEY_CURRENT_USER, full.c_str());
}

STDAPI DllUnregisterServer()
{
    for (const wchar_t *e : EXTS)
    {
        DeleteIfOurs(std::wstring(e) + L"\\" + THUMB_SHELLEX, CLSID_TEXT);
        DeleteIfOurs(std::wstring(L"SystemFileAssociations\\") + e + L"\\" + THUMB_SHELLEX, CLSID_TEXT);
        DeleteIfOurs(std::wstring(e) + L"\\" + PREVIEW_SHELLEX, PREVIEW_TEXT);
        DeleteIfOurs(std::wstring(L"SystemFileAssociations\\") + e + L"\\" + PREVIEW_SHELLEX, PREVIEW_TEXT);
    }
    RegDeleteTreeW(HKEY_CURRENT_USER, (std::wstring(L"Software\\Classes\\CLSID\\") + CLSID_TEXT).c_str());
    RegDeleteTreeW(HKEY_CURRENT_USER, (std::wstring(L"Software\\Classes\\CLSID\\") + PREVIEW_TEXT).c_str());
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\PreviewHandlers", 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS)
    {
        RegDeleteValueW(k, PREVIEW_TEXT);
        RegCloseKey(k);
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return S_OK;
}

BOOL APIENTRY DllMain(HMODULE m, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) { g_module = m; DisableThreadLibraryCalls(m); }
    return TRUE;
}
