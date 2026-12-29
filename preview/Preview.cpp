// Preview.cpp -- el PANEL DE VISTA PREVIA del Explorador (Alt+P) para .i3d y .mi3d (IPreviewHandler).
//
// Corre en prevhost.exe, a integridad baja, y recibe el fichero como IStream (como las
// miniaturas): se lee por un i3d::Source, en hilos aparte, sin colgar el Explorador.
//
//   .mi3d   un MOSAICO de sus miembros: su thumbnail, su etiqueta, el color de su plano y su
//           tamano; la rueda lo desplaza; un clic abre ese miembro
//   .i3d    (o un miembro) su IMAGEN: el corte, con una barra de corte y otra de tiempo (> para
//           el cine); el raton como en los visores DICOM: izquierdo ventana/nivel, central
//           desplazar, derecho zoom (doble clic: todo como al abrir); la rueda
//           cambia de corte; y su INFO: los info.* VISIBLES de la cabecera, y los de la parte
//           OCULTA solo con un clic expreso. Los nombres, IDs, fechas de nacimiento y
//           direcciones no se muestran nunca (el panel se ve en pantallas compartidas)
//
// Teclas: arriba/abajo el corte, izquierda/derecha el tiempo, espacio el cine, I la info,
// Retroceso / Esc vuelve al mosaico. Lo que se lee: entero si son 64 M voxeles o menos; si
// no, solo el primer instante (si cabe); si tampoco, solo el thumbnail.
#include "Shell.h"
#include "../cpp/mi3d.hpp"
#include <map>
#include <set>

namespace {

const wchar_t *CLASS_NAME = L"I3DPreviewWindow";

// GetDpiForWindow (Windows 10 1607) buscada al ejecutar: asi compila con cualquier Windows SDK
// (el 10.0.10240 no la declara) y, sin ella, los ppp de la pantalla
UINT DpiOf(HWND w)
{
    using F = UINT(WINAPI *)(HWND);
    static const F f = (F)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    if (f) return f(w);
    HDC dc = GetDC(w);
    const int d = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc) ReleaseDC(w, dc);
    return (UINT)d;
}
enum { MSG_DATA = WM_APP + 1, MSG_THUMBS = WM_APP + 2, TIMER_CINE = 1 };
const int64_t MAX_VOXELS = 64LL << 20;          // los que se pasan a float (256 MB)

std::wstring W(const std::string &s)
{
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string Num(double x)
{
    char b[32];
    snprintf(b, sizeof(b), "%.6g", x);
    return b;
}

// lo que no se ensena nunca: quien es el paciente y el personal
bool Identity(const std::string &k)
{
    static const std::set<std::string> keys = { "PatientName", "PatientID", "IssuerOfPatientID", "xPerson", "xPersonHash", "OtherPatientNames",
        "PatientBirthName", "PatientMotherBirthName", "PatientBirthDate", "PatientBirthTime", "xPatientBirthDatenum", "PatientAddress",
        "PatientTelephoneNumbers", "InstitutionAddress", "OperatorsName", "PersonName" };
    return keys.count(k) || k.rfind("OtherPatientIDs", 0) == 0 || k.find("Physician") != std::string::npos;
}

// ---- un hilo de lectura: comparte esto con el panel; el panel puede irse antes que el hilo
struct Tile {
    int n = 0;
    std::string tag, dims;
    Image im;
    bool ok = false, done = false;
};
struct ThumbJob {
    std::atomic<bool> cancel{ false };
    std::mutex m;
    std::vector<Tile> tiles;
};
struct DataJob {
    std::atomic<bool> cancel{ false };
    std::mutex m;
    std::vector<float> data;
    int64_t nt = 0;                       // los instantes leidos (1: solo el primero)
    bool done = false;
    std::string err;
};

// un hilo que cuenta como un objeto vivo de la DLL (no se descarga con el corriendo)
template <class F>
void Spawn(F f)
{
    InterlockedIncrement(&g_locks);
    std::thread([f]() mutable {
        try { f(); } catch (...) {}
        InterlockedDecrement(&g_locks);
    }).detach();
}

} // namespace

class PreviewHandler : public IPreviewHandler, public IInitializeWithStream, public IObjectWithSite, public IOleWindow
{
    LONG refs = 1;
    IStream *stream = nullptr;
    IUnknown *site = nullptr;
    HWND parent = nullptr, wnd = nullptr;
    RECT rc = {};
    int dpi = 96;
    HFONT font = nullptr, bold = nullptr;

    std::shared_ptr<StreamSource> src;
    std::shared_ptr<i3d::Container> C;
    std::string error;

    // el mosaico
    std::shared_ptr<ThumbJob> tj;
    int scroll = 0, hoverTile = -1;
    std::vector<std::pair<RECT, int>> tileRects;      // (rectangulo, indice en tiles)

    // el stack mostrado
    enum View { Mosaic, Picture, Info } view = Mosaic;
    std::shared_ptr<const i3d::File> F;
    int member = 0;                       // 0: un .i3d
    std::string title;
    Image thumb;                          // mientras se lee la data
    std::shared_ptr<DataJob> dj;
    int64_t ni = 0, nj = 0, nk = 1, nt = 1, nc = 1;
    int k = 0, t = 0;
    float lo = 0, hi = 1, autoLo = 0, autoHi = 1;
    double di = 1, dj2 = 1;               // el tamano fisico de un pixel
    std::string plane = "unk";
    bool playing = false;
    // la info
    struct Row { std::string key, value; bool visible; };
    std::vector<Row> rows;
    std::vector<std::pair<std::string, std::string>> geometry;
    bool showHidden = false;
    int infoScroll = 0;

    // el raton
    enum Drag { None, Window, Pan, Zoom, SliceBar, TimeBar } drag = None;
    double zoom = 1, panX = 0, panY = 0;     // de la imagen: sobre el encaje en el panel
    POINT dragFrom = {}, zoomAt = {};
    float lo0 = 0, hi0 = 1;
    RECT rcBack = {}, rcImage = {}, rcInfo = {}, rcHidden = {}, rcK = {}, rcT = {}, rcPlay = {}, rcArea = {};

public:
    PreviewHandler() { InterlockedIncrement(&g_locks); }
    virtual ~PreviewHandler()
    {
        Close();
        if (site) site->Release();
        InterlockedDecrement(&g_locks);
    }

    // ---- IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == IID_IPreviewHandler) *ppv = static_cast<IPreviewHandler *>(this);
        else if (riid == IID_IInitializeWithStream) *ppv = static_cast<IInitializeWithStream *>(this);
        else if (riid == IID_IObjectWithSite) *ppv = static_cast<IObjectWithSite *>(this);
        else if (riid == IID_IOleWindow) *ppv = static_cast<IOleWindow *>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs); }
    IFACEMETHODIMP_(ULONG) Release() override { LONG r = InterlockedDecrement(&refs); if (r == 0) delete this; return r; }

    // ---- IInitializeWithStream
    IFACEMETHODIMP Initialize(IStream *s, DWORD) override
    {
        if (!s) return E_INVALIDARG;
        if (stream) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        stream = s; stream->AddRef();
        return S_OK;
    }

    // ---- IObjectWithSite
    IFACEMETHODIMP SetSite(IUnknown *s) override
    {
        if (site) site->Release();
        site = s;
        if (site) site->AddRef();
        return S_OK;
    }
    IFACEMETHODIMP GetSite(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        return site ? site->QueryInterface(riid, ppv) : E_FAIL;
    }

    // ---- IOleWindow
    IFACEMETHODIMP GetWindow(HWND *h) override { if (!h) return E_POINTER; *h = wnd; return wnd ? S_OK : E_FAIL; }
    IFACEMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }

    // ---- IPreviewHandler
    IFACEMETHODIMP SetWindow(HWND h, const RECT *r) override
    {
        if (!h || !r) return E_INVALIDARG;
        parent = h; rc = *r;
        if (wnd) { SetParent(wnd, parent); Place(); }
        return S_OK;
    }
    IFACEMETHODIMP SetRect(const RECT *r) override
    {
        if (!r) return E_INVALIDARG;
        rc = *r;
        Place();
        return S_OK;
    }
    IFACEMETHODIMP DoPreview() override
    {
        if (!parent || !stream) return E_FAIL;
        if (!wnd && !Create()) return E_FAIL;
        Load();
        ShowWindow(wnd, SW_SHOW);
        InvalidateRect(wnd, nullptr, FALSE);
        return S_OK;
    }
    IFACEMETHODIMP Unload() override { Close(); return S_OK; }
    IFACEMETHODIMP SetFocus() override { if (wnd) ::SetFocus(wnd); return S_OK; }
    IFACEMETHODIMP QueryFocus(HWND *h) override { if (!h) return E_POINTER; *h = ::GetFocus(); return *h ? S_OK : HRESULT_FROM_WIN32(GetLastError()); }
    IFACEMETHODIMP TranslateAccelerator(MSG *msg) override
    {
        // lo que no es nuestro (F5, Alt+P...), al marco del Explorador
        HRESULT hr = S_FALSE;
        IPreviewHandlerFrame *frame = nullptr;
        if (site && SUCCEEDED(site->QueryInterface(IID_PPV_ARGS(&frame))))
        {
            hr = frame->TranslateAccelerator(msg);
            frame->Release();
        }
        return hr;
    }

private:
    int S(int x) const { return MulDiv(x, dpi, 96); }

    void Place()
    {
        if (wnd) SetWindowPos(wnd, nullptr, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    bool Create()
    {
        static bool registered = false;
        if (!registered)
        {
            WNDCLASSEXW wc = { sizeof(wc) };
            wc.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
            wc.lpfnWndProc = Proc;
            wc.hInstance = g_module;
            wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
            wc.lpszClassName = CLASS_NAME;
            if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
            registered = true;
        }
        wnd = CreateWindowExW(0, CLASS_NAME, L"", WS_CHILD | WS_CLIPCHILDREN, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                              parent, nullptr, g_module, this);
        if (!wnd) return false;
        dpi = (int)DpiOf(wnd);
        if (dpi <= 0) dpi = 96;
        font = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        bold = CreateFontW(-S(12), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        return true;
    }

    void Close()
    {
        if (tj) tj->cancel = true;
        if (dj) dj->cancel = true;
        tj.reset(); dj.reset();
        if (wnd) { KillTimer(wnd, TIMER_CINE); SetWindowLongPtrW(wnd, GWLP_USERDATA, 0); DestroyWindow(wnd); wnd = nullptr; }
        if (font) { DeleteObject(font); font = nullptr; }
        if (bold) { DeleteObject(bold); bold = nullptr; }
        F.reset(); C.reset(); src.reset();
        if (stream) { stream->Release(); stream = nullptr; }
    }

    // ------------------------------------------------------------------ leer
    void Load()
    {
        error.clear();
        try
        {
            src = std::make_shared<StreamSource>(stream);
            char magic[4] = {};
            if (src->read(0, magic, 4) != 4) throw i3d::Error("truncated", "the file is empty");
            if (!std::memcmp(magic, "MI3D", 4))
            {
                C = std::make_shared<i3d::Container>(src, "preview.mi3d");
                auto tags = i3d::mi3d::tags(*C);
                auto job = std::make_shared<ThumbJob>();
                for (int n = 1; n <= C->count(); n++)
                    if (C->present(n)) { Tile tl; tl.n = n; tl.tag = tags.count(n) ? tags[n] : ""; job->tiles.push_back(tl); }
                tj = job;
                view = Mosaic;
                auto cont = C;
                HWND w = wnd;
                Spawn([job, cont, w]() {
                    for (size_t q = 0; q < job->tiles.size() && !job->cancel; q++)
                    {
                        Tile tl;
                        { std::lock_guard<std::mutex> g(job->m); tl.n = job->tiles[q].n; }
                        try
                        {
                            i3d::File f = cont->open(tl.n);
                            const auto &sh = f.data_shape();
                            std::string d;
                            for (size_t a = 0; a < sh.size() && a < 4; a++) d += (a ? "\xC3\x97" : "") + std::to_string(sh[a]);   // x
                            tl.dims = d;
                            tl.ok = ImageOf(f, tl.im);
                            if (!tl.ok) { tl.im.planeName = PlaneName(f.transform()); tl.im.plane = PlaneColor(tl.im.planeName); }
                        }
                        catch (...) {}
                        {
                            std::lock_guard<std::mutex> g(job->m);
                            auto &dst = job->tiles[q];
                            dst.dims = tl.dims; dst.im = std::move(tl.im); dst.ok = tl.ok; dst.done = true;
                        }
                        if (q % 6 == 5 || q + 1 == job->tiles.size()) PostMessageW(w, MSG_THUMBS, 0, 0);
                    }
                });
            }
            else Open(std::make_shared<i3d::File>(src, "preview.i3d", std::map<std::string, std::string>{}), 0, "");
        }
        catch (const std::exception &e) { error = e.what(); }
        catch (...) { error = "cannot read the file"; }
    }

    // un stack: su geometria, su info y, en otro hilo, su data
    void Open(std::shared_ptr<const i3d::File> f, int n, const std::string &tag)
    {
        error.clear();
        if (dj) dj->cancel = true;
        dj.reset();
        playing = false; KillTimer(wnd, TIMER_CINE);
        F = f; member = n;
        const auto &sh = f->data_shape();
        ni = sh.size() > 0 ? sh[0] : 1; nj = sh.size() > 1 ? sh[1] : 1; nk = sh.size() > 2 ? sh[2] : 1; nt = sh.size() > 3 ? sh[3] : 1;
        nc = 1;
        for (size_t a = 4; a < sh.size(); a++) nc *= sh[a];
        k = (int)(nk - 1) / 2; t = 0;
        zoom = 1; panX = panY = 0;
        plane = PlaneName(f->transform());
        // el tamano fisico de un pixel: el paso de la rejilla por la norma de la columna de A
        const auto &A = f->transform();
        const auto &X = f->grid('X'), &Y = f->grid('Y');
        const double ci = std::sqrt(A[0] * A[0] + A[4] * A[4] + A[8] * A[8]), cj = std::sqrt(A[1] * A[1] + A[5] * A[5] + A[9] * A[9]);
        di = ci * (X.size() > 1 ? std::fabs(X[1] - X[0]) : 1); dj2 = cj * (Y.size() > 1 ? std::fabs(Y[1] - Y[0]) : 1);
        if (!(di > 0) || !std::isfinite(di)) di = 1;
        if (!(dj2 > 0) || !std::isfinite(dj2)) dj2 = 1;
        std::string dims;
        for (size_t a = 0; a < sh.size(); a++) dims += (a ? "\xC3\x97" : "") + std::to_string(sh[a]);
        title = (n > 0 ? std::to_string(n) + ": " + tag + "    " : "") + dims + " " + i3d::type_name(f->data_type()) + "    " + plane;
        thumb = Image();
        try { ImageOf(*f, thumb); } catch (...) {}
        Rows();
        view = Picture;
        // la data, en otro hilo
        auto job = std::make_shared<DataJob>();
        dj = job;
        HWND w = wnd;
        const int64_t voxels = ni * nj * nk * nt * nc;
        Spawn([job, f, w, voxels]() {
            try
            {
                const size_t es = i3d::type_size(f->data_type());
                if (voxels <= MAX_VOXELS)
                {
                    std::vector<uint8_t> raw(f->data_bytes());
                    f->read_data(raw.data(), raw.size());
                    std::vector<float> v(raw.size() / es);
                    if (!ToFloat(raw.data(), f->data_type(), v.size(), v.data())) throw i3d::Error("badType", "cannot show data of this type");
                    std::lock_guard<std::mutex> g(job->m);
                    job->data = std::move(v); job->nt = f->data_shape().size() > 3 ? f->data_shape()[3] : 1;
                }
                // el primer instante solo, si sus bloques caben: se descomprimen enteros (2026-12-28, ZC108)
                else if ((int64_t)(f->first_frame_bytes() / es) <= MAX_VOXELS && f->first_frame_max_block() <= std::max<uint64_t>(MAX_FRAME, f->first_frame_bytes()))
                {
                    std::vector<uint8_t> raw(f->first_frame_bytes());
                    f->read_first_frame(raw.data(), raw.size());
                    std::vector<float> v(raw.size() / es);
                    if (!ToFloat(raw.data(), f->data_type(), v.size(), v.data())) throw i3d::Error("badType", "cannot show data of this type");
                    std::lock_guard<std::mutex> g(job->m);
                    job->data = std::move(v); job->nt = 1;
                }
                else { std::lock_guard<std::mutex> g(job->m); job->err = "too large to preview: its thumbnail"; }
            }
            catch (const std::exception &e) { std::lock_guard<std::mutex> g(job->m); job->err = e.what(); }
            catch (...) { std::lock_guard<std::mutex> g(job->m); job->err = "cannot read its data"; }
            { std::lock_guard<std::mutex> g(job->m); job->done = true; }
            if (!job->cancel) PostMessageW(w, MSG_DATA, 0, 0);
        });
    }

    // los info.*: visibles (los que estan en el texto de la cabecera) u ocultos
    void Rows()
    {
        rows.clear(); geometry.clear(); infoScroll = 0; showHidden = false;
        std::set<std::string> vis;
        const std::string &h = F->header();
        size_t p = 0;
        while (p < h.size())
        {
            size_t e = h.find('\n', p);
            if (e == std::string::npos) e = h.size();
            if (h.compare(p, 5, "info.") == 0)
            {
                size_t q = p + 5;
                while (q < e && h[q] != ' ' && h[q] != '\t' && h[q] != '=' && h[q] != '(') q++;
                vis.insert(h.substr(p + 5, q - p - 5));
            }
            p = e + 1;
        }
        const bool i3db = F->hidden();
        for (const auto &in : F->infos())
        {
            std::string v;
            if (Identity(in.name)) v = "(not shown)";
            else if (in.kind == 'n') { for (size_t q = 0; q < in.numbers.size() && q < 16; q++) v += (q ? "  " : "") + Num(in.numbers[q]); if (in.numbers.size() > 16) v += "  ..."; }
            else if (in.kind == 't') { if (in.text.size() > 1) v = "[" + std::to_string(in.text.size()) + "]  "; for (size_t q = 0; q < in.text.size() && q < 6; q++) v += (q ? "  |  " : "") + in.text[q]; if (in.text.size() > 6) v += "  ..."; }
            else if (in.kind == 'o') v = in.text.empty() ? "" : in.text[0];
            else v = "(error) " + in.err;
            rows.push_back({ in.name, v, !i3db && vis.count(in.name) > 0 });
        }
        std::stable_partition(rows.begin(), rows.end(), [](const Row &r) { return r.visible; });
        const auto &sh = F->data_shape();
        std::string d;
        for (size_t a = 0; a < sh.size(); a++) d += (a ? " x " : "") + std::to_string(sh[a]);
        geometry.push_back({ "data", d + "  " + i3d::type_name(F->data_type()) });
        geometry.push_back({ "plane", plane });
        geometry.push_back({ "pixel", Num(di) + " x " + Num(dj2) + " mm" });
        const auto &Z = F->grid('Z'), &T = F->grid('T');
        if (Z.size() > 1) geometry.push_back({ "Z", std::to_string(Z.size()) + " values, " + Num(Z.front()) + " .. " + Num(Z.back()) });
        if (T.size() > 1) geometry.push_back({ "T", std::to_string(T.size()) + " values, " + Num(T.front()) + " .. " + Num(T.back()) });
        geometry.push_back({ "header", i3db ? "I3Db: all of it hidden" : std::to_string(std::count_if(rows.begin(), rows.end(), [](const Row &r) { return r.visible; })) + " info.* visible, " +
                                                std::to_string(std::count_if(rows.begin(), rows.end(), [](const Row &r) { return !r.visible; })) + " in the hidden part" });
    }

    void DataArrived()
    {
        if (!dj) return;
        std::lock_guard<std::mutex> g(dj->m);
        if (!dj->done) return;
        if (!dj->data.empty())
        {
            // la ventana: del primer instante
            Percentiles(dj->data.data(), (size_t)std::min<int64_t>((int64_t)dj->data.size(), ni * nj * nk), autoLo, autoHi);
            lo = autoLo; hi = autoHi;
        }
        InvalidateRect(wnd, nullptr, FALSE);
    }

    // ------------------------------------------------------------------ dibujar
    static void Text(HDC dc, const std::wstring &s, RECT r, COLORREF c, UINT fmt = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX)
    {
        SetTextColor(dc, c);
        DrawTextW(dc, s.c_str(), (int)s.size(), &r, fmt);
    }

    static void Fill(HDC dc, RECT r, COLORREF c)
    {
        HBRUSH b = CreateSolidBrush(c);
        FillRect(dc, &r, b);
        DeleteObject(b);
    }

    void Button(HDC dc, RECT r, const std::wstring &s, bool on)
    {
        Fill(dc, r, on ? RGB(70, 110, 170) : RGB(52, 52, 60));
        Text(dc, s, r, on ? RGB(255, 255, 255) : RGB(210, 210, 215), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    // una imagen BGRA encajada en r con su proporcion fisica (sx: el ancho de un pixel / el alto)
    static RECT Blit(HDC dc, const uint32_t *px, int w, int h, RECT r, double sx, double zoom = 1, double panX = 0, double panY = 0)
    {
        const double aw = w * sx, ah = h;
        const double s = std::min((r.right - r.left) / aw, (r.bottom - r.top) / ah) * zoom;
        const int dw = std::max(1, (int)std::lround(aw * s)), dh = std::max(1, (int)std::lround(ah * s));
        const int x = r.left + (r.right - r.left - dw) / 2 + (int)std::lround(panX), y = r.top + (r.bottom - r.top - dh) / 2 + (int)std::lround(panY);
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        SetStretchBltMode(dc, dw >= w ? COLORONCOLOR : HALFTONE);   // ampliar: sin suavizar (los pixeles)
        SetBrushOrgEx(dc, 0, 0, nullptr);
        StretchDIBits(dc, x, y, dw, dh, 0, 0, w, h, px, &bi, DIB_RGB_COLORS, SRCCOPY);
        return { x, y, x + dw, y + dh };
    }

    void Paint(HDC dc, RECT all)
    {
        Fill(dc, all, RGB(24, 24, 28));
        SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        const int H = S(28);
        RECT head = { 0, 0, all.right, H };
        Fill(dc, head, RGB(36, 36, 42));
        rcBack = rcImage = rcInfo = rcHidden = rcK = rcT = rcPlay = rcArea = {};
        if (!error.empty())
        {
            // el error de un miembro: el boton de volver sigue ahi (2026-12-28, ZC110: no habia
            // forma de ver los demas), y las casillas del mosaico, que no se ven, no se pinchan
            tileRects.clear();
            if (C && tj)
            {
                rcBack = { S(6), S(4), S(80), H - S(4) };
                Button(dc, rcBack, L"\x25C0 stacks", false);
            }
            RECT r = { S(10), H, all.right - S(10), all.bottom };
            Text(dc, L"Cannot preview this file:\n" + W(error), r, RGB(240, 170, 90), DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
            return;
        }
        int x = S(6);
        if (C && view != Mosaic)
        {
            rcBack = { x, S(4), x + S(74), H - S(4) };
            Button(dc, rcBack, L"\x25C0 stacks", false);
            x = rcBack.right + S(8);
        }
        if (view == Mosaic)
        {
            std::wstring head2 = tj ? std::to_wstring(tj->tiles.size()) + L" stacks" : L"";
            SelectObject(dc, bold);
            Text(dc, head2, { x, 0, all.right - S(6), H }, RGB(235, 235, 240));
            SelectObject(dc, font);
            PaintMosaic(dc, { 0, H, all.right, all.bottom });
            return;
        }
        rcInfo = { all.right - S(56), S(4), all.right - S(6), H - S(4) };
        rcImage = { rcInfo.left - S(60), S(4), rcInfo.left - S(6), H - S(4) };
        Button(dc, rcImage, L"Image", view == Picture);
        Button(dc, rcInfo, L"Info", view == Info);
        SelectObject(dc, bold);
        Text(dc, W(title), { x, 0, rcImage.left - S(8), H }, RGB(235, 235, 240));
        SelectObject(dc, font);
        if (view == Picture) PaintPicture(dc, { 0, H, all.right, all.bottom });
        else PaintInfo(dc, { 0, H, all.right, all.bottom });
    }

    void PaintMosaic(HDC dc, RECT r)
    {
        tileRects.clear();
        if (!tj) return;
        std::lock_guard<std::mutex> g(tj->m);
        const int tw = S(140), th = tw + S(36), gap = S(8);
        const int cols = std::max(1, (int)((r.right - r.left - gap) / (tw + gap)));
        const int rows2 = (int)((tj->tiles.size() + cols - 1) / cols);
        const int total = rows2 * (th + gap) + gap, viewH = r.bottom - r.top;
        scroll = std::clamp(scroll, 0, std::max(0, total - viewH));
        const int x0 = r.left + (r.right - r.left - cols * (tw + gap) + gap) / 2;
        HRGN clip = CreateRectRgn(r.left, r.top, r.right, r.bottom);
        SelectClipRgn(dc, clip);
        for (size_t q = 0; q < tj->tiles.size(); q++)
        {
            const int c = (int)(q % cols), rr = (int)(q / cols);
            RECT box = { x0 + c * (tw + gap), r.top + gap + rr * (th + gap) - scroll, 0, 0 };
            box.right = box.left + tw; box.bottom = box.top + th;
            if (box.bottom < r.top || box.top > r.bottom) continue;
            tileRects.push_back({ box, (int)q });
            const Tile &tl = tj->tiles[q];
            Fill(dc, box, (int)q == hoverTile ? RGB(60, 70, 90) : RGB(36, 36, 42));
            RECT img = { box.left + S(4), box.top + S(4), box.right - S(4), box.top + tw - S(4) };
            if (tl.ok)
            {
                RECT d = Blit(dc, tl.im.px.data(), tl.im.w, tl.im.h, img, 1.0);
                Fill(dc, { d.left, img.bottom, d.right, img.bottom + S(3) }, tl.im.plane);
            }
            else Text(dc, tl.done ? L"(no image)" : L"\x2026", img, RGB(130, 130, 140), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            RECT l1 = { box.left + S(4), box.top + tw, box.right - S(4), box.top + tw + S(16) };
            RECT l2 = { l1.left, l1.bottom, l1.right, l1.bottom + S(16) };
            Text(dc, std::to_wstring(tl.n) + L": " + W(tl.tag), l1, RGB(230, 230, 235));
            if (tl.done)
            {
                Text(dc, W(tl.dims), l2, RGB(160, 160, 170));
                Text(dc, W(tl.im.planeName), l2, tl.im.plane, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        }
        SelectClipRgn(dc, nullptr);
        DeleteObject(clip);
    }

    void PaintPicture(HDC dc, RECT r)
    {
        const int bar = S(24);
        const int nbars = (nk > 1 ? 1 : 0) + (nt > 1 ? 1 : 0);
        rcArea = { r.left + S(4), r.top + S(4), r.right - S(4), r.bottom - nbars * bar - S(6) };
        bool have = false;
        std::wstring status;
        int64_t ntl = 1;
        if (dj)
        {
            std::lock_guard<std::mutex> g(dj->m);
            if (!dj->done) status = L"reading\x2026";
            else if (!dj->err.empty()) status = W(dj->err);
            if (!dj->data.empty())
            {
                have = true;
                ntl = dj->nt;
                const int tt = (int)std::min<int64_t>(t, ntl - 1);
                std::vector<uint32_t> px((size_t)(ni * nj));
                const float sc = 255.0f / std::max(hi - lo, 1e-12f);
                auto G = [&](float v) { float q = (v - lo) * sc; return (uint32_t)(q <= 0 ? 0 : q >= 255 ? 255 : q); };
                const int64_t plane3 = ni * nj, vol = plane3 * nk, frame = vol * ntl;
                const float *d = dj->data.data() + plane3 * k + vol * tt;
                for (int64_t q = 0; q < plane3; q++)
                {
                    if (nc == 3) { uint32_t R = G(d[q]), Gc = G(d[q + frame]), B = G(d[q + 2 * frame]); px[(size_t)q] = 0xFF000000u | (R << 16) | (Gc << 8) | B; }
                    else { uint32_t v = G(d[q]); px[(size_t)q] = 0xFF000000u | (v << 16) | (v << 8) | v; }
                }
                HRGN clip = CreateRectRgn(rcArea.left, rcArea.top, rcArea.right, rcArea.bottom);
                SelectClipRgn(dc, clip);
                Blit(dc, px.data(), (int)ni, (int)nj, rcArea, di / dj2, zoom, panX, panY);
                SelectClipRgn(dc, nullptr);
                DeleteObject(clip);
            }
        }
        if (!have && thumb.w > 0) Blit(dc, thumb.px.data(), thumb.w, thumb.h, rcArea, 1.0);
        // la linea de arriba: corte, tiempo, ventana
        std::wstring o = L"k " + std::to_wstring(k + 1) + L"/" + std::to_wstring(nk) + L"   t " + std::to_wstring(t + 1) + L"/" + std::to_wstring(nt);
        if (have) o += L"   W " + W(Num(hi - lo)) + L"  L " + W(Num((hi + lo) / 2));
        if (have && ntl < nt) o += L"   (first instant only)";
        if (!status.empty()) o += L"   " + status;
        RECT tr = { rcArea.left + S(4), rcArea.top + S(2), rcArea.right, rcArea.top + S(20) };
        SIZE sz; GetTextExtentPoint32W(dc, o.c_str(), (int)o.size(), &sz);
        Fill(dc, { tr.left - S(3), tr.top, tr.left + sz.cx + S(3), tr.bottom }, RGB(0, 0, 0));
        Text(dc, o, tr, RGB(225, 225, 225));
        // las barras
        int y = rcArea.bottom + S(4);
        if (nk > 1) { rcK = Bar(dc, { r.left, y, r.right, y + bar }, L"slice " + std::to_wstring(k + 1) + L"/" + std::to_wstring(nk), k, (int)nk, false); y += bar; }
        if (nt > 1) { rcT = Bar(dc, { r.left, y, r.right, y + bar }, L"time " + std::to_wstring(t + 1) + L"/" + std::to_wstring(nt), t, (int)nt, true); }
    }

    // una barra: su etiqueta, su pista y su cursor; devuelve la pista
    RECT Bar(HDC dc, RECT r, const std::wstring &label, int v, int n, bool play)
    {
        Text(dc, label, { r.left + S(8), r.top, r.left + S(90), r.bottom }, RGB(200, 200, 205));
        RECT track = { r.left + S(94), r.top + r.bottom - r.top - S(14), r.right - S(10), 0 };
        track.top = (r.top + r.bottom) / 2 - S(2); track.bottom = track.top + S(4);
        if (play)
        {
            rcPlay = { r.right - S(36), r.top + S(2), r.right - S(8), r.bottom - S(2) };
            Button(dc, rcPlay, playing ? L"\x275A\x275A" : L"\x25B6", playing);
            track.right = rcPlay.left - S(10);
        }
        Fill(dc, track, RGB(80, 80, 90));
        const int x = track.left + (n > 1 ? (int)((int64_t)(track.right - track.left) * v / (n - 1)) : 0);
        Fill(dc, { x - S(4), track.top - S(6), x + S(4), track.bottom + S(6) }, RGB(90, 150, 230));
        return { track.left, r.top, track.right, r.bottom };
    }

    void PaintInfo(HDC dc, RECT r)
    {
        const int lh = S(18), kw = S(190);
        int y = r.top + S(6) - infoScroll;
        auto line = [&](const std::string &key, const std::string &val, COLORREF kc, COLORREF vc) {
            if (y + lh > r.top && y < r.bottom)
            {
                Text(dc, W(key), { r.left + S(10), y, r.left + kw, y + lh }, kc);
                Text(dc, W(val), { r.left + kw + S(6), y, r.right - S(6), y + lh }, vc);
            }
            y += lh;
        };
        auto heading = [&](const std::wstring &s) {
            y += S(4);
            if (y + lh > r.top && y < r.bottom) { SelectObject(dc, bold); Text(dc, s, { r.left + S(6), y, r.right, y + lh }, RGB(140, 180, 240)); SelectObject(dc, font); }
            y += lh;
        };
        HRGN clip = CreateRectRgn(r.left, r.top, r.right, r.bottom);
        SelectClipRgn(dc, clip);
        heading(L"Stack");
        for (auto &[a, b] : geometry) line(a, b, RGB(170, 170, 180), a == "plane" ? PlaneColor(plane) : RGB(225, 225, 230));
        const auto nv = std::count_if(rows.begin(), rows.end(), [](const Row &x) { return x.visible; });
        heading(L"info.* visible \x2014 human-readable in the header (" + std::to_wstring(nv) + L")");
        for (auto &rw : rows) if (rw.visible) line(rw.key, rw.value, RGB(170, 170, 180), RGB(225, 225, 230));
        const size_t nh = rows.size() - nv;
        if (nh > 0)
        {
            y += S(6);
            rcHidden = { r.left + S(6), y, r.left + S(330), y + S(22) };
            Button(dc, rcHidden, (showHidden ? L"\x25BE Hide the hidden part (" : L"\x25B8 Show the hidden part (") + std::to_wstring(nh) + L")", showHidden);
            y += S(26);
            if (showHidden) for (auto &rw : rows) if (!rw.visible) line(rw.key, rw.value, RGB(150, 130, 190), RGB(190, 175, 225));
        }
        infoMax = std::max<int>(0, (int)(y + infoScroll - r.bottom + S(10)));
        SelectClipRgn(dc, nullptr);
        DeleteObject(clip);
    }
    int infoMax = 0;

    // ------------------------------------------------------------------ raton y teclas
    void SetK(int v) { k = std::clamp(v, 0, (int)nk - 1); InvalidateRect(wnd, nullptr, FALSE); }
    void SetT(int v) { t = std::clamp(v, 0, (int)nt - 1); InvalidateRect(wnd, nullptr, FALSE); }
    int BarValue(RECT bar, int x, int n) const
    {
        if (n <= 1 || bar.right <= bar.left) return 0;
        return (int)std::lround((double)(x - bar.left) / (bar.right - bar.left) * (n - 1));
    }
    static bool In(RECT r, POINT p) { return PtInRect(&r, p) != 0; }

    void Play(bool on)
    {
        playing = on && nt > 1;
        if (playing) SetTimer(wnd, TIMER_CINE, 80, nullptr); else KillTimer(wnd, TIMER_CINE);
        InvalidateRect(wnd, nullptr, FALSE);
    }

    void ToMosaic()
    {
        if (!C || !tj) return;
        error.clear();
        Play(false);
        if (dj) dj->cancel = true;
        dj.reset(); F.reset();
        view = Mosaic;
        InvalidateRect(wnd, nullptr, FALSE);
    }

    void OpenTile(int q)
    {
        if (!tj || !C || q < 0) return;
        int n; std::string tag;
        { std::lock_guard<std::mutex> g(tj->m); if (q >= (int)tj->tiles.size()) return; n = tj->tiles[q].n; tag = tj->tiles[q].tag; }
        try { Open(std::make_shared<i3d::File>(C->open(n)), n, tag); }
        catch (const std::exception &e) { error = e.what(); }
        InvalidateRect(wnd, nullptr, FALSE);
    }

    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT:
        {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(wnd, &ps);
            RECT r; GetClientRect(wnd, &r);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, std::max(1L, r.right), std::max(1L, r.bottom));
            HGDIOBJ old = SelectObject(mem, bmp);
            try { Paint(mem, r); } catch (...) {}
            BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
            EndPaint(wnd, &ps);
            return 0;
        }
        case MSG_THUMBS: InvalidateRect(wnd, nullptr, FALSE); return 0;
        case MSG_DATA: DataArrived(); return 0;
        case WM_TIMER:
            if (wp == TIMER_CINE && playing) { t = (t + 1) % (int)nt; InvalidateRect(wnd, nullptr, FALSE); }
            return 0;
        case WM_LBUTTONDOWN:
        {
            ::SetFocus(wnd);
            POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            if (In(rcBack, p)) { ToMosaic(); return 0; }
            if (In(rcImage, p)) { view = Picture; InvalidateRect(wnd, nullptr, FALSE); return 0; }
            if (In(rcInfo, p)) { view = Info; InvalidateRect(wnd, nullptr, FALSE); return 0; }
            if (view == Mosaic) { for (auto &[r, q] : tileRects) if (In(r, p)) { OpenTile(q); break; } return 0; }
            if (view == Info) { if (In(rcHidden, p)) { showHidden = !showHidden; InvalidateRect(wnd, nullptr, FALSE); } return 0; }
            if (In(rcPlay, p)) { Play(!playing); return 0; }
            if (In(rcK, p)) { drag = SliceBar; SetCapture(wnd); SetK(BarValue(rcK, p.x, (int)nk)); return 0; }
            if (In(rcT, p)) { drag = TimeBar; SetCapture(wnd); Play(false); SetT(BarValue(rcT, p.x, (int)nt)); return 0; }
            if (In(rcArea, p)) { drag = Window; dragFrom = p; lo0 = lo; hi0 = hi; SetCapture(wnd); }
            return 0;
        }
        // como los visores DICOM (y el explorador): izquierdo ventana/nivel, central desplazar,
        // derecho zoom (arriba acerca, alrededor del punto pulsado)
        case WM_MBUTTONDOWN: case WM_RBUTTONDOWN:
        {
            POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            if (view == Picture && In(rcArea, p)) { ::SetFocus(wnd); drag = msg == WM_MBUTTONDOWN ? Pan : Zoom; dragFrom = zoomAt = p; SetCapture(wnd); }
            return 0;
        }
        case WM_LBUTTONUP: case WM_MBUTTONUP: case WM_RBUTTONUP:
            if (drag != None) { drag = None; ReleaseCapture(); }
            return 0;
        case WM_LBUTTONDBLCLK:
            if (view == Picture && In(rcArea, { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) })) { lo = autoLo; hi = autoHi; zoom = 1; panX = panY = 0; InvalidateRect(wnd, nullptr, FALSE); }
            else Handle(WM_LBUTTONDOWN, wp, lp);
            return 0;
        case WM_MOUSEMOVE:
        {
            POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            if (drag == SliceBar) SetK(BarValue(rcK, p.x, (int)nk));
            else if (drag == TimeBar) SetT(BarValue(rcT, p.x, (int)nt));
            else if (drag == Window)
            {
                // horizontal: el ancho de la ventana; vertical: el nivel (como los visores DICOM)
                const float w = hi0 - lo0, c = (hi0 + lo0) / 2;
                const float w2 = std::max(w * (float)std::exp((p.x - dragFrom.x) / 200.0), 1e-6f);
                const float c2 = c - (p.y - dragFrom.y) * w / 300.0f;
                lo = c2 - w2 / 2; hi = c2 + w2 / 2;
                InvalidateRect(wnd, nullptr, FALSE);
            }
            else if (drag == Pan) { panX += p.x - dragFrom.x; panY += p.y - dragFrom.y; dragFrom = p; InvalidateRect(wnd, nullptr, FALSE); }
            else if (drag == Zoom)
            {
                // el punto pulsado se queda quieto
                const double f = std::exp(-(p.y - dragFrom.y) * 0.01);
                const double cx = (rcArea.left + rcArea.right) / 2.0 + panX, cy = (rcArea.top + rcArea.bottom) / 2.0 + panY;
                panX += (zoomAt.x - cx) * (1 - f); panY += (zoomAt.y - cy) * (1 - f);
                zoom = std::clamp(zoom * f, 0.1, 64.0);
                dragFrom = p;
                InvalidateRect(wnd, nullptr, FALSE);
            }
            else if (view == Mosaic)
            {
                int h = -1;
                for (auto &[r, q] : tileRects) if (In(r, p)) h = q;
                if (h != hoverTile) { hoverTile = h; InvalidateRect(wnd, nullptr, FALSE); }
            }
            return 0;
        }
        case WM_MOUSEWHEEL:
        {
            const int d = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : -1;
            if (view == Mosaic) { scroll -= d * S(60); InvalidateRect(wnd, nullptr, FALSE); }
            else if (view == Info) { infoScroll = std::clamp(infoScroll - d * S(54), 0, infoMax + infoScroll); InvalidateRect(wnd, nullptr, FALSE); }
            else if (nk > 1) SetK(k + d);
            else SetT(t + d);
            return 0;
        }
        case WM_KEYDOWN:
            switch (wp)
            {
            case VK_UP: SetK(k + 1); return 0;
            case VK_DOWN: SetK(k - 1); return 0;
            case VK_RIGHT: Play(false); SetT(t + 1); return 0;
            case VK_LEFT: Play(false); SetT(t - 1); return 0;
            case VK_SPACE: Play(!playing); return 0;
            case VK_HOME: SetK(0); return 0;
            case VK_END: SetK((int)nk - 1); return 0;
            case 'I': if (F) { view = view == Info ? Picture : Info; InvalidateRect(wnd, nullptr, FALSE); } return 0;
            case VK_BACK: case VK_ESCAPE: ToMosaic(); return 0;
            }
            break;
        case WM_GETDLGCODE: return DLGC_WANTARROWS | DLGC_WANTCHARS;
        }
        return DefWindowProcW(wnd, msg, wp, lp);
    }

    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
    {
        if (msg == WM_NCCREATE)
        {
            auto *self = (PreviewHandler *)((CREATESTRUCTW *)lp)->lpCreateParams;
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
            self->wnd = h;
        }
        auto *self = (PreviewHandler *)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (!self) return DefWindowProcW(h, msg, wp, lp);
        try { return self->Handle(msg, wp, lp); }
        catch (...) { return 0; }
    }
};

HRESULT CreatePreviewHandler(REFIID riid, void **ppv)
{
    auto *p = new (std::nothrow) PreviewHandler();
    if (!p) return E_OUTOFMEMORY;
    HRESULT hr = p->QueryInterface(riid, ppv);
    p->Release();
    return hr;
}
