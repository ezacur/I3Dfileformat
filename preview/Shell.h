// Shell.h -- lo que comparten las piezas de I3DShell.dll: las miniaturas (I3DShell.cpp) y el panel
// de vista previa (Preview.cpp). El lector (cpp/i3d.cpp) va compilado dentro.
#pragma once
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <shlwapi.h>
#include <thumbcache.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <new>
#include <mutex>
#include <atomic>
#include <thread>
#include <memory>
#include <cmath>
#include <string>
#include <vector>
#include <algorithm>
#include "../cpp/i3d.hpp"

extern HMODULE g_module;
extern LONG g_locks;              // objetos vivos, LockServer e hilos de lectura: DllCanUnloadNow

// {C0CDABD6-93CD-40FB-A7F0-F9D3C6EA96BA} las miniaturas; {13F6772F-F802-424A-A498-76E5C6993FD6} el panel
static const CLSID CLSID_I3DThumbnails = { 0xc0cdabd6, 0x93cd, 0x40fb, { 0xa7, 0xf0, 0xf9, 0xd3, 0xc6, 0xea, 0x96, 0xba } };
static const CLSID CLSID_I3DPreview = { 0x13f6772f, 0xf802, 0x424a, { 0xa4, 0x98, 0x76, 0xe5, 0xc6, 0x99, 0x3f, 0xd6 } };

// ---- el IStream que da Windows, como i3d::Source (Seek + Read, bajo un mutex)
struct StreamSource : i3d::Source {
    IStream *s;
    int64_t n = 0;
    mutable std::mutex m;
    explicit StreamSource(IStream *st) : s(st)
    {
        s->AddRef();
        STATSTG st2 = {};
        if (SUCCEEDED(s->Stat(&st2, STATFLAG_NONAME))) n = (int64_t)st2.cbSize.QuadPart;
    }
    ~StreamSource() override { s->Release(); }
    int64_t size() const override { return n; }
    int64_t read(int64_t off, void *p, int64_t len) const override
    {
        std::lock_guard<std::mutex> g(m);
        if (off < 0 || off >= n || len <= 0) return 0;
        LARGE_INTEGER li; li.QuadPart = off;
        if (FAILED(s->Seek(li, STREAM_SEEK_SET, nullptr))) return 0;
        int64_t got = 0;
        while (got < len)
        {
            ULONG want = (ULONG)std::min<int64_t>(len - got, 1 << 30), k = 0;
            HRESULT hr = s->Read((char *)p + got, want, &k);
            if (FAILED(hr) || k == 0) break;
            got += k;
        }
        return got;
    }
};

// ---- una imagen BGRA (un thumbnail, o un corte) y su plano
struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px;          // BGRA, de arriba abajo
    COLORREF plane = RGB(128, 128, 128);
    std::string planeName = "unk";
    int64_t frames = 0;                // cortes x instantes
};

COLORREF PlaneColor(const std::string &n);
std::string PlaneName(const std::array<double, 16> &A);       // slicePlaneName de DICOMstack
bool ImageOf(const i3d::File &f, Image &im);                   // el thumbnail, o el corte central
// lo que se descomprime como mucho de UN bloque para ensenar el primer instante (2026-12-28, ZC108)
static const int64_t MAX_FRAME = 64LL << 20;
// bytes de un tipo del formato a float (NaN e Inf a 0); false: un tipo que no conoce, sin tocar out
bool ToFloat(const uint8_t *raw, i3d::Type t, size_t n, float *out);
// el 2.o y el 98.o percentil (sobre una muestra)
void Percentiles(const float *v, size_t n, float &lo, float &hi);

HRESULT CreatePreviewHandler(REFIID riid, void **ppv);
