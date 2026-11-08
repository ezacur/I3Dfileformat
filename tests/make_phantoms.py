"""Un conjunto SINTETICO para el explorador (ningun dato real): 3 pacientes ficticios, 4 estudios .mi3d
(un fantoma tipo TC y cortes cardiacos sa/hla/vla/lvot con cine), un .i3d suelto y un I3Db.
Cada stack con info.* visibles (estudio, serie, plano...) y ocultos (nombre, nacimiento, xPerson)."""
import ctypes as C, os, sys, numpy as np
# uso: python tests/make_phantoms.py CARPETA_DE_SALIDA   (con cpp/build/i3d.dll y mi3d.dll compiladas)
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
B = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'cpp', 'build')
M = C.CDLL(os.path.join(B, 'mi3d.dll')); L = C.CDLL(os.path.join(B, 'i3d.dll'))
for lib, p in ((M, 'mi3d_'), (L, 'i3d_')):
    getattr(lib, p + 'new').restype = C.c_void_p
    for f in ('set_data', 'set_thumbnail'): getattr(lib, p + f).argtypes = [C.c_void_p, C.c_void_p, C.c_char_p, C.c_int, C.POINTER(C.c_int64)]
    for a in 'XYZT': getattr(lib, p + f'set_{a}grid').argtypes = [C.c_void_p, C.POINTER(C.c_double), C.c_int64]
    getattr(lib, p + 'set_transform').argtypes = [C.c_void_p, C.POINTER(C.c_double)]
    getattr(lib, p + 'add_info_text').argtypes = [C.c_void_p, C.c_char_p, C.c_char_p, C.c_int, C.c_char_p]
    getattr(lib, p + 'add_info_numbers').argtypes = [C.c_void_p, C.c_char_p, C.POINTER(C.c_double), C.c_int64, C.c_int, C.c_char_p]
    getattr(lib, p + 'set_option').argtypes = [C.c_void_p, C.c_char_p, C.c_char_p]
    getattr(lib, p + 'write').argtypes = [C.c_void_p, C.c_char_p]
    getattr(lib, p + 'free').argtypes = [C.c_void_p]
M.mi3d_add_stack.argtypes = [C.c_void_p, C.c_char_p]; M.mi3d_set_note.argtypes = [C.c_void_p, C.c_int, C.c_char_p]
M.mi3d_wlast_error.restype = C.c_char_p; M.mi3d_wlast_error.argtypes = [C.c_void_p]
L.i3d_wlast_error.restype = C.c_char_p; L.i3d_wlast_error.argtypes = [C.c_void_p]

def D(a): a = np.ascontiguousarray(a, dtype='f8'); return a.ctypes.data_as(C.POINTER(C.c_double)), a

def phantom(P, t, nt, s):
    """HU de un torso: aire, cuerpo, pulmones, columna, corazon que late (t de nt). P: (...,3) LPS mm."""
    x, y, z = P[..., 0] / s, P[..., 1] / s, P[..., 2] / s
    v = np.full(x.shape, -1000.0)
    body = (x / 160) ** 2 + (y / 110) ** 2 < 1
    v[body] = 40
    lung = (((x - 70) / 55) ** 2 + (y / 70) ** 2 + (z / 120) ** 2 < 1) | (((x + 70) / 55) ** 2 + (y / 70) ** 2 + (z / 120) ** 2 < 1)
    v[lung & body] = -820
    v[((x / 18) ** 2 + ((y - 80) / 18) ** 2 < 1) & body] = 700           # columna
    r = 42 + 8 * np.cos(2 * np.pi * t / max(nt, 1))
    hc = np.array([15, -30, 10])
    d = np.sqrt((x - hc[0]) ** 2 + (y - hc[1]) ** 2 + ((z - hc[2]) / 1.3) ** 2)
    v[d < r + 6] = 60; v[d < r] = 300                                   # miocardio y sangre con contraste
    v += np.random.default_rng(0).normal(0, 12, v.shape)
    return v

def axes(n):
    n = np.asarray(n, float); n /= np.linalg.norm(n)
    ref = np.array([0, 0, 1.0]) if abs(n[2]) < 0.9 else np.array([0, 1.0, 0])
    u = np.cross(ref, n); u /= np.linalg.norm(u)
    v = np.cross(n, u)
    return u, v, n

def sph(e, a): return [np.cos(e) * np.cos(a), np.cos(e) * np.sin(a), np.sin(e)]

def stack(lib, p, w, tag, u, v, n, ni, nj, nk, nt, dx, dz, center, info_vis, info_hid, scale, wcwl=None):
    X = np.arange(ni) * dx; Y = np.arange(nj) * dx; Z = np.arange(nk) * dz; T = np.arange(nt) * 40.0
    o = np.asarray(center) - u * X[-1] / 2 - v * Y[-1] / 2 - n * Z[-1] / 2
    A = np.eye(4); A[:3, 0] = u; A[:3, 1] = v; A[:3, 2] = n; A[:3, 3] = o
    I, J, K = np.meshgrid(X, Y, Z, indexing='ij')
    P = o + I[..., None] * u + J[..., None] * v + K[..., None] * n
    data = np.stack([phantom(P, t, nt, scale) for t in range(nt)], axis=-1).astype('<i2')     # (ni,nj,nk,nt)
    dims = (C.c_int64 * 4)(ni, nj, nk, nt)
    getattr(lib, p + 'set_data')(w, data.tobytes(order='F'), b'int16', 4, dims)
    for a, g in zip('XYZT', (X, Y, Z, T)):
        ptr, keep = D(g); getattr(lib, p + f'set_{a}grid')(w, ptr, len(g))
    ptr, keep = D(A.reshape(-1)); getattr(lib, p + 'set_transform')(w, ptr)
    # thumbnail: el corte del medio, 2.o-98.o percentil, a lo sumo 12 frames
    mid = data[:, :, nk // 2, :min(nt, 12)].astype(float)
    lo, hi = np.percentile(mid, [2, 98]); th = np.clip((mid - lo) / max(hi - lo, 1) * 255, 0, 255).astype(np.uint8)
    th = np.transpose(th, (1, 0, 2))[:, :, None, :]                    # {filas=j, cols=i, 1, f}
    tdims = (C.c_int64 * 4)(*th.shape)
    getattr(lib, p + 'set_thumbnail')(w, np.asfortranarray(th).tobytes(order='F'), b'uint8', 4, tdims)
    for k, val in info_vis.items(): getattr(lib, p + 'add_info_text')(w, k.encode(), val.encode(), 1, None)
    if wcwl:
        for k, val in zip(('WindowCenter', 'WindowWidth'), wcwl):
            ptr, keep = D([val]); getattr(lib, p + 'add_info_numbers')(w, k.encode(), ptr, 1, 1, None)
    for k, val in info_hid.items(): getattr(lib, p + 'add_info_text')(w, k.encode(), val.encode(), 0, None)

PEOPLE = [  # todo inventado
    dict(PatientID='SYN001', PatientName='SYNTHETIC^ONE', PatientSex='F', PatientAge='054Y', PatientBirthDate='19700101', xPerson='SYN001-F-1970'),
    dict(PatientID='SYN002', PatientName='SYNTHETIC^TWO', PatientSex='M', PatientAge='061Y', PatientBirthDate='19630505', xPerson='SYN002-M-1963'),
    dict(PatientID='SYN003', PatientName='SYNTHETIC^THREE', PatientSex='M', PatientAge='047Y', PatientBirthDate='19770909', xPerson='SYN003-M-1977'),
]
VIEWS = {'sa': sph(0.08901179, 2.6511552), 'hla': sph(0.7414651, -1.2644244), 'vla': sph(0.050688144, 0.3527201), 'lvot': sph(0.5067367, -0.085288696)}
hc = np.array([15, -30, 10])

def study(fname, person, desc, date, kind, scale=1.0):
    m = M.mi3d_new(); notes = []
    hid = {k: person[k] for k in ('PatientName', 'PatientBirthDate', 'xPerson')}
    vis0 = {k: person[k] for k in ('PatientID', 'PatientSex', 'PatientAge')} | {'StudyDescription': desc, 'StudyDate': date, 'Manufacturer': 'SYNTH'}
    plan = []
    if kind in ('ct', 'both'):
        plan += [('AX', 'CT thorax axial', (1, 0, 0), (0, 1, 0), (0, 0, 1), 112, 96, 48, 1, 3.0, 5.0, (0, 0, 0)),
                 ('COR', 'CT thorax coronal MPR', (1, 0, 0), (0, 0, -1), (0, 1, 0), 112, 96, 12, 1, 3.0, 12.0, (0, 0, 0)),
                 ('SAG', 'CT thorax sagittal MPR', (0, 1, 0), (0, 0, -1), (1, 0, 0), 96, 96, 12, 1, 3.0, 20.0, (0, 0, 0))]
    if kind in ('cardiac', 'both'):
        for pn, ns, nt in (('sa', 8, 16), ('hla', 1, 16), ('vla', 1, 16), ('lvot', 1, 16)):
            u, v, n = axes(VIEWS[pn])
            plan.append((pn, f'cine {pn}', tuple(u), tuple(v), tuple(n), 80, 80, ns, nt, 2.0, 8.0, tuple(hc * scale)))
    for q, (pn, sd, u, v, n, ni, nj, nk, nt, dx, dz, c) in enumerate(plan, 1):
        sn = str(100 + q)
        M.mi3d_add_stack(m, f'{sn}.{sd}'.encode())
        vis = vis0 | {'Modality': 'CT' if pn in ('AX', 'COR', 'SAG') else 'MR', 'PlaneName': pn, 'SeriesNumber': sn, 'SeriesDescription': sd}
        stack(M, 'mi3d_', m, sd, np.array(u, float), np.array(v, float), np.array(n, float), ni, nj, nk, nt, dx, dz, c, vis, hid, scale,
              (40, 400) if pn in ('AX', 'COR', 'SAG') else None)
        notes.append((q, f'{sn}  {sd}   10:{10 + q:02d}'))
    M.mi3d_set_note(m, 0, b'series of each stack')
    for q, t in notes: M.mi3d_set_note(m, q, t.encode())
    if M.mi3d_write(m, os.path.join(out, fname).encode()): raise SystemExit(M.mi3d_wlast_error(m).decode())
    M.mi3d_free(m)

study('SYN001.Thorax CT.mi3d', PEOPLE[0], 'Thorax CT', '20240310', 'ct')
study('SYN001.Cardiac MR.mi3d', PEOPLE[0], 'Cardiac MR', '20240402', 'cardiac')
study('SYN002.Chest and heart.mi3d', PEOPLE[1], 'Chest and heart', '20231120', 'both')
study('SYN003.Thorax CT (small).mi3d', PEOPLE[2], 'Thorax CT', '20250115', 'ct', scale=0.85)
# un .i3d suelto, y el mismo como I3Db (toda la cabecera oculta)
for name, hidden in (('loose_axial.i3d', 0), ('loose_axial_I3Db.i3d', 1)):
    w = L.i3d_new()
    stack(L, 'i3d_', w, 'ax', np.array([1., 0, 0]), np.array([0, 1., 0]), np.array([0, 0, 1.]), 96, 96, 20, 1, 3.5, 6.0, (0, 0, 0),
          {k: PEOPLE[2][k] for k in ('PatientID', 'PatientSex')} | {'StudyDescription': 'Loose file', 'PlaneName': 'AX', 'Modality': 'CT'},
          {k: PEOPLE[2][k] for k in ('PatientName', 'xPerson')}, 1.0)
    if hidden: L.i3d_set_option(w, b'Hidden', b'1')
    if L.i3d_write(w, os.path.join(out, name).encode()): raise SystemExit(L.i3d_wlast_error(w).decode())
    L.i3d_free(w)
print(sorted(os.listdir(out)))
