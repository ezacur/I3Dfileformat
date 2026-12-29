# check_preview.py -- la extension del Explorador (preview\build\I3DShell.dll) SIN registrarla, con
# ThumbTest.exe y PreviewTest.exe (preview\build.bat), sobre ficheros sinteticos:
#   ZC107  un volumen logical se ve como el mismo en uint8 (salia negro), en la miniatura
#   ZC108  sin thumbnail, un instante pequeno dentro de un bloque de mas de 64 MB: sin miniatura (lo
#          descomprimia entero); una PNG que infla muy por encima de su imagen: tampoco
#   ZE102  el color del plano con la normal a 0 / 0,1 / 0,5 / 1 / 2 grados de cada eje: el nombre que
#          da slicePlaneName de DICOMstack (0,02 rad; la tabla, medida con el el 2026-12-28)
#   ZC110  el panel de un .mi3d con un miembro ilegible: tras pincharlo, ESC vuelve al mosaico
# (2026-12-28, la auditoria 2026-12-24)
#
#   python check_preview.py [DIR]    DIR: donde estan I3DShell.dll y los dos .exe (preview\build)
#
# Las ventanas salen en un escritorio aparte de Windows (CreateDesktop), no en la pantalla.
import os, sys, ctypes as C, shutil, struct, subprocess, tempfile, zlib
from ctypes import wintypes as W
import numpy as np
from imagecodecs import png_decode
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import i3d_ctypes

B = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, '..', 'preview', 'build'))
DLL = os.path.join(B, 'I3DShell.dll')
L = C.CDLL(os.path.join(here, '..', 'cpp', 'build', 'i3d.dll'));  M = C.CDLL(os.path.join(here, '..', 'cpp', 'build', 'mi3d.dll'))
P, S, I, I64 = C.c_void_p, C.c_char_p, C.c_int, C.c_int64
for lib, name, res, args in ((L, 'i3d_new', P, []), (L, 'i3d_free', None, [P]), (L, 'i3d_write', I, [P, S]), (L, 'i3d_wlast_error', S, [P]),
                             (L, 'i3d_set_data', I, [P, P, S, I, C.POINTER(I64)]), (L, 'i3d_set_transform', I, [P, C.POINTER(C.c_double)]), (L, 'i3d_set_option', I, [P, S, S]),
                             (M, 'mi3d_write_files', I, [S, I, C.POINTER(S), C.POINTER(S), I64, S, I])):
    f = getattr(lib, name);  f.restype = res;  f.argtypes = args
TMP = tempfile.mkdtemp(prefix='check_preview_')
def T(n): return os.path.join(TMP, n)
fails = []
def ok(name, good, why=''):
    print(('  ok   ' if good else '  FAIL ') + name + ('' if good else '  ' + str(why)))
    if not good: fails.append(name)

def write(name, a, A=None, opts=()):
    a = np.asfortranarray(a);  w = L.i3d_new();  tn = {np.dtype(v): k for k, v in i3d_ctypes.NP.items()}[a.dtype]
    rc = L.i3d_set_data(w, a.ctypes.data, tn.encode(), a.ndim, (I64 * a.ndim)(*a.shape))
    if A is not None: rc = rc or L.i3d_set_transform(w, (C.c_double * 16)(*np.asarray(A, float).ravel()))
    for k, v in opts: rc = rc or L.i3d_set_option(w, k, v)
    rc = rc or L.i3d_write(w, T(name).encode())
    if rc: raise RuntimeError(L.i3d_wlast_error(w).decode())
    L.i3d_free(w);  return T(name)

def thumb(f):                                      # la miniatura de 128 (RGB), o None
    o = T('th');  shutil.rmtree(o, ignore_errors=True);  os.makedirs(o)
    subprocess.run([os.path.join(B, 'ThumbTest.exe'), DLL, o, '128', f], capture_output=True, timeout=120)
    q = os.listdir(o)
    return png_decode(open(os.path.join(o, q[0]), 'rb').read())[..., :3].astype(int) if q else None

class SI(C.Structure):
    _fields_ = [('cb', W.DWORD), ('r', W.LPWSTR), ('desk', W.LPWSTR), ('title', W.LPWSTR)] + [(n, W.DWORD) for n in ('x', 'y', 'xs', 'ys', 'xc', 'yc', 'fill', 'flags')] + \
               [('show', W.WORD), ('r2', W.WORD), ('r3', P), ('i', W.HANDLE), ('o', W.HANDLE), ('e', W.HANDLE)]
class PI(C.Structure): _fields_ = [('p', W.HANDLE), ('t', W.HANDLE), ('pid', W.DWORD), ('tid', W.DWORD)]
K = C.WinDLL('kernel32', use_last_error=True);  U = C.WinDLL('user32', use_last_error=True)
U.CreateDesktopW.restype = W.HANDLE;  U.CreateDesktopW.argtypes = [W.LPCWSTR, P, P, W.DWORD, W.DWORD, P]
K.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD];  K.TerminateProcess.argtypes = [W.HANDLE, W.UINT];  K.CloseHandle.argtypes = [W.HANDLE]
def shots(f, steps):
    """steps: [(nombre, ordenes)] -> {nombre: captura}. En el escritorio aparte alguna sale en negro: se
    repite, y vale la primera en que se ve el fondo del panel"""
    for n, _ in steps:
        for q in range(6):
            if os.path.isfile(T('%s_%d.png' % (n, q))): os.remove(T('%s_%d.png' % (n, q)))
    s = ['wait 500']
    for n, cmds in steps:
        s += cmds
        for q in range(6): s += ['size %d 740' % (880 + q % 2), 'wait 150', 'shot ' + T('%s_%d.png' % (n, q))]
    open(T('script.txt'), 'w').write('\n'.join(s + ['quit', '']))
    desk = 'check_preview_%d' % os.getpid();  hd = U.CreateDesktopW(desk, None, None, 0, 0x10000000, None)
    si = SI();  si.cb = C.sizeof(SI);  si.desk = desk;  pi = PI()
    cl = C.create_unicode_buffer(subprocess.list2cmdline([os.path.join(B, 'PreviewTest.exe'), DLL, f, T('script.txt')]))
    if not hd or not K.CreateProcessW(None, cl, None, None, False, 0x08000000, None, None, C.byref(si), C.byref(pi)): raise OSError('CreateProcess %d' % C.get_last_error())
    if K.WaitForSingleObject(pi.p, 60000): K.TerminateProcess(pi.p, 99)      # el que ha lanzado esta prueba
    K.CloseHandle(pi.p);  K.CloseHandle(pi.t);  U.CloseDesktop(W.HANDLE(hd))
    out = {}
    for n, _ in steps:
        for q in range(6):
            g = T('%s_%d.png' % (n, q))
            if not os.path.isfile(g): continue
            im = png_decode(open(g, 'rb').read())[..., :3].astype(int)
            if (abs(im - [24, 24, 28]).sum(2) == 0).sum() > 1000: out[n] = im[60:, :850];  break
    return out

try:
    yy, xx = np.mgrid[:64, :64];  disk = np.repeat(((yy - 32)**2 + (xx - 32)**2 < 300)[:, :, None], 3, 2)

    print('-- logical (ZC107)')
    a, b_ = thumb(write('u8.i3d', disk.astype(np.uint8))), thumb(write('lo.i3d', disk))
    ok('the thumbnail of a logical volume is that of the same in uint8, and not black', a is not None and b_ is not None and np.array_equal(a, b_) and a[64, 64].min() > 200, (a is None, b_ is None))

    print('-- what a thumbnail may inflate (ZC108)')
    big = np.zeros((512, 512, 1, 40));  big[100:300, 100:300] = 50
    opt = ((b'Blocks', b'volume'), (b'MaxBlockBytes', b'1e12'))
    ok('the first instant in a block of its own: a thumbnail', thumb(write('small.i3d', big[..., :1], opts=opt)) is not None)
    ok('the same instant inside a block of 84 MB: none', thumb(write('big.i3d', big, opts=opt)) is None)
    def png8(idat):
        ch = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
        return b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', 8, 8, 8, 0, 0, 0, 0)) + ch(b'IDAT', zlib.compress(idat, 9)) + ch(b'IEND', b'')
    for name, extra in (('png_ok.i3d', 0), ('png_big.i3d', 50 * 1000 * 1000)):
        p = png8((b'\0' + b'\xc8' * 8) * 8 + bytes(extra))
        # los datos, todo ceros (negro): si no es del thumbnail, no hay nada claro en la imagen
        open(T(name), 'wb').write(b'I3D01\nX = 0.0 : 1.0 : 7.0\nY = 0.0 : 1.0 : 7.0\nZ = 0.0\nT = 0.0\ndata = <raw uint8 @0:63>\nthumbnail = <png uint8 {8 8} @64:%d>\n---\n' % (63 + len(p)) + bytes(64) + p)
        im = thumb(T(name));  good = im is not None and im[64, 64].min() > 150
        ok('an 8x8 PNG, %s' % ('as it should be: shown' if not extra else 'inflating to 50 MB: not shown'), good if not extra else not good, im is None)

    print('-- the plane, tilted from each axis (ZE102)')
    COLOR = {'AX': (31, 119, 180), 'COR': (44, 160, 44), 'SAG': (240, 120, 0), 'hla': (0, 160, 170), 'vla': (215, 70, 160)}
    AT2 = {'AX': 'hla', 'COR': 'vla', 'SAG': 'vla'}
    for ax in ('AX', 'COR', 'SAG'):
        for g in (0, 0.1, 0.5, 1, 2):
            c, s = np.cos(np.radians(g)), np.sin(np.radians(g))
            i, j = {'AX': ((1, 0, 0), (0, c, s)), 'COR': ((1, 0, 0), (0, s, -c)), 'SAG': ((-s, c, 0), (0, 0, 1))}[ax]
            A = np.eye(4);  A[:3, 0], A[:3, 1], A[:3, 2] = i, j, np.cross(i, j)
            im = thumb(write('t.i3d', disk.astype(np.uint8), A));  want = AT2[ax] if g == 2 else ax
            got = None if im is None else tuple(im[-1, 64])
            ok('%s tilted %g degrees: %s' % (ax, g, want), got is not None and max(abs(np.subtract(got, COLOR[want]))) <= 3, got)

    print('-- the panel: back from a member that cannot be read (ZC110)')
    g = write('g.i3d', disk.astype(np.uint8));  c = T('c.mi3d')
    assert M.mi3d_write_files(c.encode(), 3, (S * 3)(*[g.encode()] * 3), (S * 3)(b'one', b'two', b'three'), 0, None, 0) == 0
    r = bytearray(open(c, 'rb').read());  o = i3d_ctypes.MI3DFile(c).range(2)[0];  r[o:o + 3] = b'ZZZ';  open(c, 'wb').write(r)
    STEPS = [('m0', ['key HOME']), ('good', ['click 150 200', 'wait 400']), ('m2', ['key ESC']), ('bad', ['click 450 200']), ('m4', ['key ESC']), ('again', ['click 150 200', 'wait 400'])]
    s = {}                                          # alguna captura sale en negro (cada vez otra): se repite la secuencia entera
    for _ in range(6):                              # hasta tener las seis; lo que se compara es lo mismo
        for k, v in shots(c, STEPS).items(): s.setdefault(k, v)
        if len(s) == len(STEPS): break
    eq = lambda x, y: float((abs(s[x] - s[y]).sum(2) > 30).mean()) < 0.01
    if len(s) < 6: ok('the six captures of the panel', False, sorted(s))
    else:
        ok('a good member opens, and ESC goes back to the mosaic', not eq('m0', 'good') and eq('m0', 'm2'))
        ok('a bad member shows its error, and ESC goes back to the mosaic', not eq('m0', 'bad') and eq('m0', 'm4'))
        ok('and a good member opens again after it', eq('good', 'again'))
finally:
    shutil.rmtree(TMP, ignore_errors=True)
print('check_preview: %d failed' % len(fails))
sys.exit(1 if fails else 0)
