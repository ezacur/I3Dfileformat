# check_edit.py -- lo que necesita el MI3D Editor, por la API en C de las DLL
# (cpp/build/i3d.dll y mi3d.dll), comprobado con el lector de referencia
# (read_i3d.py, escrito desde la SPEC):
#   i3d_edit / _preview / _report   un GUION: set, visible, hidden, remove
#   i3d_quote                       un texto como lo escribe la cabecera
#   mi3d_edit                       el guion sobre UN miembro de un .mi3d
#   mi3d_reorder                    los miembros en otro orden, numerados 1..K
#   mi3d_extract                    un miembro a un .i3d, byte a byte
#   mi3d_relabel                    la etiqueta y la nota de un miembro
#   (2026-12-01, ronda 4 de la auditoria) el ESCRITOR: un bloque que JPEG-LS no puede (DF110) va
#   en zlib; los '$' de los textos de info.* y las plantillas (DF120); nan / inf en info.*
#   (DF120); el corregistro registration.* en un .i3d y en un .mi3d, y que lo conserva todo lo
#   que reescribe una cabecera (DF104)
#   (2026-12-02, ronda 5) el renombrado final sustituye un destino que otro handle tiene abierto
#   compartiendo el borrado (la reserva de convert_to_MI3D: MI110), y no deja nada en la carpeta actual
#   (2026-12-28, la auditoria 2026-12-24) el .lock lo cogen write, anonymize, edit y reorder (ZC101);
#   como mucho 100 000 miembros (ZC109); los numeros de un 'set', los del lector (ZC112); set_data y
#   set_thumbnail con unas dimensiones que desbordan (ZC114); una PNG que infla de mas (ZC108)
#
#   python check_edit.py            (con numpy e imagecodecs, para read_i3d)
import os, sys, tempfile, shutil, ctypes as C
import numpy as np
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
from read_i3d import read_i3d, read_mi3d

L = C.CDLL(os.path.join(here, '..', 'cpp', 'build', 'i3d.dll'))
M = C.CDLL(os.path.join(here, '..', 'cpp', 'build', 'mi3d.dll'))
P, S, I, I64 = C.c_void_p, C.c_char_p, C.c_int, C.c_int64
def sig(lib, name, res, args):
    f = getattr(lib, name); f.restype = res; f.argtypes = args
sig(L, 'i3d_new', P, []);  sig(L, 'i3d_free', None, [P]);  sig(L, 'i3d_write', I, [P, S]);  sig(L, 'i3d_wlast_error', S, [P])
sig(L, 'i3d_set_data', I, [P, P, S, I, C.POINTER(I64)])
sig(L, 'i3d_add_info_text', I, [P, S, S, I, S]);  sig(L, 'i3d_add_info_json', I, [P, S, S, I, S])
sig(L, 'i3d_add_info_numbers', I, [P, S, C.POINTER(C.c_double), I64, I, S])
sig(L, 'i3d_edit', I, [S, S, S]);  sig(L, 'i3d_edit_preview', I, [S, S]);  sig(L, 'i3d_edit_report', S, [])
sig(L, 'i3d_quote', S, [S]);  sig(L, 'i3d_last_error', S, [P]);  sig(L, 'i3d_last_error_id', S, [P])
sig(M, 'mi3d_write_files', I, [S, I, C.POINTER(S), C.POINTER(S), I64, S, I])
sig(M, 'mi3d_edit', I, [S, S, I, S, S]);  sig(M, 'mi3d_edit_preview', I, [S, I, S]);  sig(M, 'mi3d_edit_report', S, [])
sig(M, 'mi3d_reorder', I, [S, S, I, C.POINTER(I), S]);  sig(M, 'mi3d_extract', I, [S, I, S])
sig(M, 'mi3d_relabel', I, [S, I, S, S, S]);  sig(M, 'mi3d_last_error', S, [P]);  sig(M, 'mi3d_last_error_id', S, [P])
sig(M, 'mi3d_remove', I, [S, I, C.POINTER(I), S])
sig(M, 'mi3d_append', I, [S, I, C.POINTER(S), C.POINTER(S), I64, S, I, C.POINTER(I)]);  sig(M, 'mi3d_anonymize', I, [S, S, S, S])
sig(L, 'i3d_wlast_error_id', S, [P]);  sig(L, 'i3d_set_thumbnail', I, [P, P, S, I, C.POINTER(I64)])
sig(L, 'i3d_open', P, [S]);  sig(L, 'i3d_close', None, [P]);  sig(L, 'i3d_thumbnail_read', I, [P, P, C.c_size_t])

b = lambda s: None if s is None else s.encode('utf-8')
fails = []
def ok(name, good, why=''):
    print(('  ok   ' if good else '  FAIL ') + name + ('' if good else '  ' + str(why)))
    if not good: fails.append(name)

TMP = tempfile.mkdtemp(prefix='check_edit_')
def T(name): return os.path.join(TMP, name)

def make_i3d(path, seed, desc, thick):
    w = L.i3d_new()
    a = (np.arange(4 * 3 * 2, dtype=np.int16) * seed).reshape((4, 3, 2), order='F')
    dims = (I64 * 3)(4, 3, 2)
    assert L.i3d_set_data(w, a.ctypes.data, b'int16', 3, dims) == 0, L.i3d_wlast_error(w)
    for k, v, vis in (('SeriesDescription', desc, 1), ('StudyDescription', 'Cardiac MR', 1), ('PatientID', 'Pid42', 0)):
        assert L.i3d_add_info_text(w, b(k), b(v), vis, None) == 0, L.i3d_wlast_error(w)
    x = (C.c_double * 1)(thick)
    assert L.i3d_add_info_numbers(w, b'SliceThickness', x, 1, 1, None) == 0
    assert L.i3d_add_info_json(w, b'ReferringPhysicianName', b'{"vr":"PN"}', 1, None) == 0
    assert L.i3d_write(w, b(path)) == 0, L.i3d_wlast_error(w)
    L.i3d_free(w)
    return a

def raw(p): return open(p, 'rb').read()
def err(lib, pfx): return (getattr(lib, pfx + '_last_error')(None) or b'').decode(), (getattr(lib, pfx + '_last_error_id')(None) or b'').decode()

try:
    print('-- i3d_edit')
    A = make_i3d(T('a.i3d'), 1, 'SA cine', 8.0)
    q = L.i3d_quote(b'cine "rest" \\ 2').decode()
    ok('i3d_quote escapes " and \\', q == '"cine \\"rest\\" \\\\ 2"', q)
    script = '\n'.join([
        '# a comment',
        'set SeriesDescription = ' + q,
        'set info.SliceThickness = 10.0',
        'set NewKey = "added"',
        'set Seq = {"vr":"SQ","Value":[{"00081150":{"vr":"UI","Value":["1.2.3"]}}]}',
        'hidden StudyDescription',
        'visible PatientID',
        'remove ReferringPhysicianName'])
    rc = L.i3d_edit_preview(b(T('a.i3d')), b(script))
    rep = L.i3d_edit_report().decode()
    ok('preview: rc 0, nothing written', rc == 0 and not os.path.exists(T('b.i3d')), err(L, 'i3d'))
    lines = {l.split('\t')[1]: l.split('\t')[2:] for l in rep.strip().split('\n')}
    ok('preview report', lines.get('NewKey') == ['new', 'visible', 'value'] and lines.get('StudyDescription') == ['visible', 'hidden', '']
       and lines.get('SeriesDescription') == ['visible', 'visible', 'value'] and lines.get('ReferringPhysicianName') == ['visible', 'removed', ''], rep)
    rc = L.i3d_edit(b(T('a.i3d')), b(T('b.i3d')), b(script))
    ok('i3d_edit rc 0', rc == 0, err(L, 'i3d'))
    R = read_i3d(T('b.i3d'))
    info = R['info']
    ok('text changed', info.get('SeriesDescription') == 'cine "rest" \\ 2', info.get('SeriesDescription'))
    ok('numbers changed', info.get('SliceThickness') == [10.0], info.get('SliceThickness'))
    ok('key added', info.get('NewKey') == 'added', info.get('NewKey'))
    ok('JSON added, raw', str(info.get('Seq', '')).startswith('{"vr":"SQ"'), info.get('Seq'))
    ok('key removed', 'ReferringPhysicianName' not in info, list(info))
    hdr = raw(T('b.i3d')).split(b'\n---\n')[0].decode('utf-8', 'replace')
    ok('StudyDescription now hidden, PatientID visible', 'info.StudyDescription' not in hdr and 'info.PatientID' in hdr and info.get('StudyDescription') == 'Cardiac MR')
    ok('data identical', np.array_equal(R['data'].reshape(A.shape, order='F') if R['data'].size == A.size else R['data'], A))
    ok('a.i3d untouched', read_i3d(T('a.i3d'))['info'].get('SeriesDescription') == 'SA cine')

    print('-- bad scripts (badScript, nothing written)')
    for name, s in (('unknown order', 'rename X'), ('bad value', 'set X = abc'), ('unclosed text', 'set X = "abc'),
                    ('bad JSON', 'set X = {"a":1'), ('variable not a text', 'set $V$ = 3'), ('set and remove', 'set X = 1\nremove X'),
                    ('set twice', 'set X = 1\nset X = 2'), ('bad key', 'set a..b = 1')):
        rc = L.i3d_edit(b(T('a.i3d')), b(T('c.i3d')), b(s))
        e, eid = err(L, 'i3d')
        ok(name, rc != 0 and eid == 'badScript' and not os.path.exists(T('c.i3d')), (rc, eid, e))

    print('-- mi3d')
    make_i3d(T('m1.i3d'), 1, 'loc', 6.0);  make_i3d(T('m2.i3d'), 2, 'SA cine', 8.0);  make_i3d(T('m3.i3d'), 3, '4CH cine', 8.0)
    files = (S * 3)(*[b(T(f)) for f in ('m1.i3d', 'm2.i3d', 'm3.i3d')]);  tags = (S * 3)(b'1.loc', b'2.SA', b'3.4CH')
    assert M.mi3d_write_files(b(T('s.mi3d')), 3, files, tags, 0, None, 0) == 0, err(M, 'mi3d')
    rc = M.mi3d_relabel(b(T('s.mi3d')), 2, b'2.SA (good)', b'repeated: the first had motion\nsecond line', None)
    C2 = read_mi3d(T('s.mi3d'))
    hdr = raw(T('s.mi3d')).split(b'\n---\n')[0].decode()
    ok('relabel: tag and note in the header', rc == 0 and '2.SA (good)' in hdr and 'repeated: the first had motion' in hdr and 'second line' in hdr, (err(M, 'mi3d'), hdr[:400]))
    same = True
    for n, f in ((1, 'm1.i3d'), (2, 'm2.i3d'), (3, 'm3.i3d')):
        M.mi3d_extract(b(T('s.mi3d')), n, b(T('rl.i3d')));  same = same and raw(T('rl.i3d')) == raw(T(f))
    ok('relabel: members untouched, byte for byte', same)

    rc = M.mi3d_extract(b(T('s.mi3d')), 2, b(T('x2.i3d')))
    ok('extract: byte for byte the original member', rc == 0 and raw(T('x2.i3d')) == raw(T('m2.i3d')), err(M, 'mi3d'))
    rc = M.mi3d_extract(b(T('s.mi3d')), 7, b(T('x7.i3d')))
    ok('extract of a member that is not there fails', rc != 0 and not os.path.exists(T('x7.i3d')))

    order = (I * 3)(3, 1, 2)
    rc = M.mi3d_reorder(b(T('s.mi3d')), b(T('r.mi3d')), 3, order, None)
    ok('reorder rc 0', rc == 0, err(M, 'mi3d'))
    got = [read_mi3d(T('r.mi3d'), n)['info']['SeriesDescription'] for n in (1, 2, 3)]
    ok('reorder: members in the new order, numbered 1..3', got == ['4CH cine', 'loc', 'SA cine'], got)
    hdr = raw(T('r.mi3d')).split(b'\n---\n')[0].decode()
    ok('reorder: tags and note travel with their member', hdr.index('3.4CH') < hdr.index('1.loc') < hdr.index('2.SA (good)') and 'repeated: the first had motion' in hdr, hdr[:500])
    for n, f in ((1, 'm3.i3d'), (2, 'm1.i3d'), (3, 'm2.i3d')):
        M.mi3d_extract(b(T('r.mi3d')), n, b(T('rx.i3d')))
        ok('reorder: member %d byte for byte %s' % (n, f), raw(T('rx.i3d')) == raw(T(f)))
    rc = M.mi3d_reorder(b(T('s.mi3d')), b(T('r2.mi3d')), 3, (I * 3)(1, 1, 2), None)
    ok('reorder with a repeated member fails', rc != 0 and not os.path.exists(T('r2.mi3d')))
    rem = (I * 1)(2)
    shutil.copy(T('s.mi3d'), T('h.mi3d'));  M.mi3d_remove(b(T('h.mi3d')), 1, rem, None)
    rc = M.mi3d_reorder(b(T('h.mi3d')), b(T('h2.mi3d')), 2, (I * 2)(3, 1), None)
    got = [read_mi3d(T('h2.mi3d'), n)['info']['SeriesDescription'] for n in (1, 2)]
    ok('reorder drops the holes', rc == 0 and got == ['4CH cine', 'loc'], (err(M, 'mi3d'), got))

    rc = M.mi3d_edit(b(T('s.mi3d')), b(T('e.mi3d')), 2, b('set SeriesDescription = "SA cine (edited)"\nset SliceThickness = 7.5'), None)
    rep = M.mi3d_edit_report().decode()
    ok('mi3d_edit rc 0, report with the member', rc == 0 and rep.startswith('2\t'), (err(M, 'mi3d'), rep))
    i2 = read_mi3d(T('e.mi3d'), 2)['info']
    ok('mi3d_edit: member 2 changed', i2.get('SeriesDescription') == 'SA cine (edited)' and i2.get('SliceThickness') == [7.5], i2)
    for n, f in ((1, 'm1.i3d'), (3, 'm3.i3d')):
        M.mi3d_extract(b(T('e.mi3d')), n, b(T('ex.i3d')))
        ok('mi3d_edit: member %d byte for byte' % n, raw(T('ex.i3d')) == raw(T(f)))
    M.mi3d_extract(b(T('e.mi3d')), 2, b(T('ex2.i3d')))
    ok('mi3d_edit: member 2 data identical', np.array_equal(read_i3d(T('ex2.i3d'))['data'], read_i3d(T('m2.i3d'))['data']))
    hdr = raw(T('e.mi3d')).split(b'\n---\n')[0].decode()
    ok('mi3d_edit: tag, note and summary kept', '2.SA (good)' in hdr and 'repeated: the first had motion' in hdr and 'info.StudyDescription = "Cardiac MR"' in hdr, hdr[:600])
    rc = M.mi3d_edit(b(T('s.mi3d')), b(T('e2.mi3d')), 9, b'set X = 1', None)
    ok('mi3d_edit of a member that is not there fails', rc != 0 and not os.path.exists(T('e2.mi3d')))

    # LA HEADERCRC (2026-11-30, la auditoria FM115): todo lo escrito arriba la lleva y cuadra
    # (contenedor y miembros); un valor del resumen cambiado a mano se lee igual, con el aviso, y
    # mi3d_reseal la rehace en su sitio (el mismo tamano, los miembros byte a byte)
    print('-- headercrc')
    import warnings
    sig(M, 'mi3d_reseal', I, [S])
    with warnings.catch_warnings(record=True) as W:
        warnings.simplefilter('always')
        good = all(read_mi3d(T(f))['header_crc'] == 1 for f in ('s.mi3d', 'r.mi3d', 'e.mi3d', 'h2.mi3d')) and \
               all(read_mi3d(T('e.mi3d'), n)['header_crc'] == 1 for n in (1, 2, 3)) and \
               all(read_i3d(T(f))['header_crc'] == 1 for f in ('a.i3d', 'b.i3d', 'm1.i3d', 'x2.i3d'))
        ok('every file written here carries a headercrc that matches', good and not any('headercrc' in str(w.message) for w in W), [str(w.message)[:120] for w in W])
    hb = raw(T('s.mi3d'))
    hv = hb.replace(b'info.StudyDescription = "Cardiac MR"', b'info.StudyDescription = "Cardiac MX"', 1)
    open(T('hv.mi3d'), 'wb').write(hv)
    with warnings.catch_warnings(record=True) as W:
        warnings.simplefilter('always')
        st = read_mi3d(T('hv.mi3d'))['header_crc']
    ok('a value changed by hand: read, with the warning', hv != hb and st == -1 and any('reseal' in str(w.message) for w in W), st)
    rc = M.mi3d_reseal(b(T('hv.mi3d')))
    after = raw(T('hv.mi3d'))
    same = True
    for n, f in ((1, 'm1.i3d'), (2, 'm2.i3d'), (3, 'm3.i3d')):
        M.mi3d_extract(b(T('hv.mi3d')), n, b(T('hx.i3d')));  same = same and raw(T('hx.i3d')) == raw(T(f))
    ok('mi3d_reseal: matches again, same size, the value kept, members byte for byte',
       rc == 0 and read_mi3d(T('hv.mi3d'))['header_crc'] == 1 and len(after) == len(hv) and b'"Cardiac MX"' in after and same, (rc, err(M, 'mi3d')))

    # ---------------------------------------------------------------- el escritor (ronda 4)
    import i3d_ctypes, re as _re
    sig(L, 'i3d_wlast_error_id', S, [P])
    sig(L, 'i3d_add_info_template', I, [P, S, S, I, S])
    sig(L, 'i3d_add_info_rows_text', I, [P, S, I64, C.POINTER(S), C.POINTER(S), I])
    sig(L, 'i3d_add_info_rows_template', I, [P, S, I64, C.POINTER(S), C.POINTER(S), I])
    sig(L, 'i3d_add_info_rows_numbers', I, [P, S, I64, C.POINTER(C.c_double), C.POINTER(S), I])
    sig(L, 'i3d_add_info_integers', I, [P, S, C.POINTER(C.c_double), I64, I, S])
    sig(L, 'i3d_add_info_rows_integers', I, [P, S, I64, C.POINTER(C.c_double), C.POINTER(S), I])
    sig(L, 'i3d_set_variable', I, [P, S, S])
    sig(L, 'i3d_set_registration_target', I, [P, S])
    sig(L, 'i3d_set_registration_transformation', I, [P, C.POINTER(C.c_double)])
    sig(L, 'i3d_open', P, [S]);  sig(L, 'i3d_close', None, [P])
    sig(L, 'i3d_registration_has', I, [P]);  sig(L, 'i3d_registration_target', S, [P])
    sig(L, 'i3d_registration_transformation', I, [P, C.POINTER(C.c_double)])
    sig(L, 'i3d_anonymize', I, [S, S, S])
    sig(M, 'mi3d_new', P, []);  sig(M, 'mi3d_free', None, [P]);  sig(M, 'mi3d_write', I, [P, S]);  sig(M, 'mi3d_wlast_error', S, [P])
    sig(M, 'mi3d_add_stack', I, [P, S]);  sig(M, 'mi3d_set_data', I, [P, P, S, I, C.POINTER(I64)])
    sig(M, 'mi3d_set_container_registration_target', I, [P, S])
    sig(M, 'mi3d_set_container_registration_transformation', I, [P, C.POINTER(C.c_double)])
    sig(M, 'mi3d_set_registration_target', I, [P, S])
    sig(M, 'mi3d_open', P, [S]);  sig(M, 'mi3d_close', None, [P])
    sig(M, 'mi3d_registration_has', I, [P]);  sig(M, 'mi3d_registration_target', S, [P])
    sig(M, 'mi3d_registration_transformation', I, [P, C.POINTER(C.c_double)])
    sig(M, 'mi3d_compact', I, [S, I, I64, S]);  sig(M, 'mi3d_reseal', I, [S])
    sig(M, 'mi3d_anonymize', I, [S, S, S, S])
    D16 = C.c_double * 16
    def strs(v): return (S * len(v))(*[b(x) for x in v])
    def header_of(p): return read_i3d(p)['header'] if 'header' in read_i3d(p) else raw(p).split(b'\n---\n')[0].decode('utf-8', 'replace')
    def text_header(p): return raw(p).split(b'\n---\n')[0].decode('utf-8', 'replace')
    def new_w(a, typ):
        w = L.i3d_new()
        dims = (I64 * a.ndim)(*a.shape)
        assert L.i3d_set_data(w, a.ctypes.data, typ, a.ndim, dims) == 0, L.i3d_wlast_error(w)
        return w

    print('-- the writer: a block JPEG-LS cannot take goes in zlib (DF110)')
    rng = np.random.default_rng(110)
    for typ, dt in ((b'uint16', np.uint16), (b'int16', np.int16)):
        a = np.asfortranarray(rng.integers(np.iinfo(dt).min, np.iinfo(dt).max, size=(64, 48, 3), endpoint=True, dtype=dt))
        w = new_w(a, typ)
        rc = L.i3d_write(w, b(T('noise.i3d')));  e = L.i3d_wlast_error(w);  L.i3d_free(w)
        if rc: ok('%s full-range noise: written' % typ.decode(), False, e);  continue
        h = text_header(T('noise.i3d'))
        dl = [l for l in h.split('\n') if l.startswith('data')]
        same_c = np.array_equal(i3d_ctypes.I3DFile(T('noise.i3d')).data()[..., 0], a)
        same_p = np.array_equal(np.asarray(read_i3d(T('noise.i3d'))['data'])[..., 0], a)
        ok('%s full-range noise: written, identical (C++ and Python), block <zlib ... shuffle>' % typ.decode(),
           same_c and same_p and dl and all(_re.search(r'<zlib\s+%s @\d+:\d+ shuffle crc0' % typ.decode(), l) for l in dl), dl)
    a = np.asfortranarray((np.arange(64 * 48 * 3) % 50).reshape(64, 48, 3).astype(np.uint16))
    w = new_w(a, b'uint16');  rc = L.i3d_write(w, b(T('smooth.i3d')));  L.i3d_free(w)
    ok('a compressible uint16 still goes in <jpegls>', rc == 0 and '<jpegls uint16' in text_header(T('smooth.i3d')))

    print('-- the writer: $ in info.* texts, templates, nan / inf (DF120)')
    a = np.asfortranarray(np.arange(4 * 3 * 2, dtype=np.int16).reshape(4, 3, 2))
    w = new_w(a, b'int16')
    r = [L.i3d_add_info_text(w, b'Price', b'US$ 5', 1, None),
         L.i3d_add_info_rows_text(w, b'Rows', 2, strs(['a$b', '$$']), strs(['', '']), 1),
         L.i3d_set_variable(w, b'DICOMDIR', b'C:/d'),
         L.i3d_add_info_template(w, b'Path', b'$DICOMDIR$/x$$y.dcm', 1, None),
         L.i3d_add_info_rows_template(w, b'planes.Filename', 2, strs(['$DICOMDIR$/1.dcm', '$DICOMDIR$/2.dcm']), None, 1),
         L.i3d_add_info_numbers(w, b'Odd', (C.c_double * 3)(float('nan'), float('inf'), float('-inf')), 3, 1, None),
         L.i3d_add_info_rows_numbers(w, b'planes.TriggerTime', 2, (C.c_double * 2)(40.0, float('nan')), None, 1),
         L.i3d_add_info_integers(w, b'SeriesNumber', (C.c_double * 1)(float('nan')), 1, 1, None),
         L.i3d_add_info_rows_integers(w, b'series.SeriesNumber', 2, (C.c_double * 2)(float('nan'), 7.0), None, 1)]
    bad1 = L.i3d_add_info_template(w, b'Lone', b'US$ 5', 1, None);  bid1 = (L.i3d_wlast_error_id(w) or b'').decode()
    bad2 = L.i3d_add_info_rows_template(w, b'Lone2', 1, strs(['$OPEN']), strs(['']), 1);  bid2 = (L.i3d_wlast_error_id(w) or b'').decode()
    rc = L.i3d_write(w, b(T('dollar.i3d')));  e = L.i3d_wlast_error(w);  L.i3d_free(w)
    ok('add_* accepted, the file written', r == [0] * 9 and rc == 0, (r, e))
    ok('a template with a lone $ (or an unclosed $NAME): badInput, not written', bad1 != 0 and bid1 == 'badInput' and bad2 != 0 and bid2 == 'badInput', (bad1, bid1, bad2, bid2))
    if rc == 0:
        h = text_header(T('dollar.i3d'))
        Rp = read_i3d(T('dollar.i3d'));  inf = Rp['info']
        ok('"US$ 5" by i3d_add_info_text: written US$$ 5, read US$ 5', 'info.Price = "US$$ 5"' in h and inf.get('Price') == 'US$ 5', (inf.get('Price'), Rp['info_errors']))
        ok('rows_text doubles the $ itself', inf.get('Rows') == ['a$b', '$$'], inf.get('Rows'))
        ok('a template: $DICOMDIR$ replaced, $$ a literal $', inf.get('Path') == 'C:/d/x$y.dcm' and '"$DICOMDIR$/x$$y.dcm"' in h, inf.get('Path'))
        ok('rows_template: planes.Filename with $DICOMDIR$', inf.get('planes.Filename') == ['C:/d/1.dcm', 'C:/d/2.dcm'], inf.get('planes.Filename'))
        odd = inf.get('Odd') or []
        ok('nan inf -inf in info.*: written, read as NaN / Inf', 'info.Odd = nan inf -inf' in h and len(odd) == 3 and np.isnan(odd[0]) and odd[1] == np.inf and odd[2] == -np.inf, odd)
        tt = inf.get('planes.TriggerTime') or []
        ok('nan in a per-plane list: read back as NaN', len(tt) == 2 and tt[0] == 40.0 and np.isnan(tt[1]), tt)
        ok('an integer attribute that is nan: written nan', _re.search(r'info\.SeriesNumber\s*= nan', h) is not None, [l for l in h.split('\n') if 'SeriesNumber' in l])
        # ronda 5 de DF120 (2026-12-02): un hueco de una lista de enteros es 'nan' y los demas siguen sin '.0' (MI122)
        sl = [l.split('#')[0].strip() for l in h.split('\n')]
        i = next((j for j, l in enumerate(sl) if l.startswith('info.series.SeriesNumber')), -1)
        rows = [sl[i].split('=', 1)[1].strip()] + sl[i + 1:i + 2] if i >= 0 else []
        sn = inf.get('series.SeriesNumber') or []
        ok('integer rows with a hole: nan / 7 (no .0), read [NaN, 7]', rows == ['nan', '7'] and len(sn) == 2 and np.isnan(sn[0]) and sn[1] == 7, (rows, sn))

        ok('every info.* reads (no info error)', not Rp['info_errors'], Rp['info_errors'])

    print('-- registration.* in an .i3d and a .mi3d (DF104)')
    G = [1.0, 0.0, 0.0, 10.5, 0.0, 0.8660254037844387, -0.5, -2.0, 0.0, 0.5, 0.8660254037844387, 3.25, 0.0, 0.0, 0.0, 1.0]
    w = new_w(a, b'int16')
    r = [L.i3d_set_registration_target(w, b('study 2 of "Pérez", 2026-11-30')), L.i3d_set_registration_transformation(w, D16(*G)),
         L.i3d_add_info_text(w, b'PatientID', b'P42', 1, None)]
    rc = L.i3d_write(w, b(T('reg.i3d')));  e = L.i3d_wlast_error(w);  L.i3d_free(w)
    ok('written', r == [0, 0, 0] and rc == 0, (r, e))
    h = text_header(T('reg.i3d'))
    ok('the header: target, the 3 rows aligned, and the rotation comment under them',
       'registration.target = "study 2 of \\"Pérez\\", 2026-11-30"' in h and _re.search(r'registration\.transformation = 1\.0 .*\n {30}0\.0 .*\n {30}0\.0 .*\n# ', h) is not None, h)
    def reg_c(p):
        f = L.i3d_open(b(p));  hs = L.i3d_registration_has(f);  t = L.i3d_registration_target(f).decode('utf-8')
        o = D16();  L.i3d_registration_transformation(f, o);  L.i3d_close(f)
        return hs, t, list(o)
    hs, t, g = reg_c(T('reg.i3d'));  Rg = read_i3d(T('reg.i3d'))['registration']
    ok('read back (C++ and Python): the same text and the same 16 numbers', hs == 3 and t == 'study 2 of "Pérez", 2026-11-30' and g == G and
       Rg.get('target') == t and np.array_equal(Rg.get('transformation'), np.array(G).reshape(4, 4)), (hs, t, g, Rg))
    ok('without them: absent (has 0, target "", identity; Python {})', reg_c(T('a.i3d')) == (0, '', list(np.eye(4).ravel())) and read_i3d(T('a.i3d'))['registration'] == {})
    w = new_w(a, b'int16')
    bad = [L.i3d_set_registration_transformation(w, D16(*(G[:12] + [0.0, 0.0, 1.0, 1.0]))), L.i3d_set_registration_transformation(w, D16(*([float('nan')] + G[1:])))]
    L.i3d_free(w)
    ok('a 4th row that is not 0 0 0 1, or a NaN: refused when writing', all(x != 0 for x in bad), bad)
    # lo que reescribe una cabecera la conserva
    rc1 = L.i3d_edit(b(T('reg.i3d')), b(T('reg_e.i3d')), b'set SeriesDescription = "x"')
    rc2 = L.i3d_anonymize(b(T('reg.i3d')), b(T('reg_a.i3d')), b'remove *\nnotes remove')
    ok('i3d_edit and i3d_anonymize (remove *) keep registration.* (the target is the user\'s, untouched)',
       rc1 == 0 and rc2 == 0 and reg_c(T('reg_e.i3d')) == (3, t, G) and reg_c(T('reg_a.i3d')) == (3, t, G) and 'PatientID' not in read_i3d(T('reg_a.i3d'))['info'],
       (rc1, rc2, err(L, 'i3d')))
    # el .mi3d: el del contenedor, y el de un miembro
    m = M.mi3d_new()
    r = [M.mi3d_set_container_registration_target(m, b'atlas MNI152'), M.mi3d_set_container_registration_transformation(m, D16(*G))]
    for k in range(2):
        r += [M.mi3d_add_stack(m, b'tag%d' % k), M.mi3d_set_data(m, a.ctypes.data, b'int16', 3, (I64 * 3)(*a.shape))]
    r += [M.mi3d_set_registration_target(m, b'member 2 target')]
    badc = M.mi3d_set_container_registration_transformation(m, D16(*(G[:12] + [1.0, 0.0, 0.0, 1.0])))
    rc = M.mi3d_write(m, b(T('reg.mi3d')));  e = M.mi3d_wlast_error(m);  M.mi3d_free(m)
    ok('.mi3d written with a container registration (and a bad one refused)', r == [0] * 7 and badc != 0 and rc == 0, (r, badc, e))
    def reg_m(p):
        f = M.mi3d_open(b(p));  hs = M.mi3d_registration_has(f);  tt = M.mi3d_registration_target(f).decode('utf-8')
        o = D16();  M.mi3d_registration_transformation(f, o);  M.mi3d_close(f)
        return hs, tt, list(o)
    Cr = read_mi3d(T('reg.mi3d'))
    ok('the container\'s: C++ and Python', reg_m(T('reg.mi3d')) == (3, 'atlas MNI152', G) and Cr['registration'].get('target') == 'atlas MNI152'
       and np.array_equal(Cr['registration'].get('transformation'), np.array(G).reshape(4, 4)) and Cr['header_crc'] == 1, (reg_m(T('reg.mi3d')), Cr['registration']))
    ok('the member\'s, its own', read_mi3d(T('reg.mi3d'), 2)['registration'] == {'target': 'member 2 target'} and read_mi3d(T('reg.mi3d'), 1)['registration'] == {})
    rcs = [M.mi3d_remove(b(T('reg.mi3d')), 1, (I * 1)(1), None), M.mi3d_compact(b(T('reg.mi3d')), 1, 0, None),
           M.mi3d_relabel(b(T('reg.mi3d')), 1, b'new tag', None, None), M.mi3d_edit(b(T('reg.mi3d')), b(T('reg_e.mi3d')), 1, b'set SeriesDescription = "y"', None),
           M.mi3d_anonymize(b(T('reg_e.mi3d')), b(T('reg_a.mi3d')), b'remove *\nnotes remove', None)]
    ok('remove, compact, relabel, edit and anonymize keep the container\'s registration.*',
       rcs == [0] * 5 and all(reg_m(T(f)) == (3, 'atlas MNI152', G) for f in ('reg.mi3d', 'reg_e.mi3d', 'reg_a.mi3d'))
       and all(read_mi3d(T(f))['header_crc'] == 1 for f in ('reg.mi3d', 'reg_e.mi3d', 'reg_a.mi3d')), (rcs, err(M, 'mi3d')))
    hb = raw(T('reg.mi3d'));  open(T('reg_h.mi3d'), 'wb').write(hb.replace(b'registration.target = "atlas MNI152"', b'registration.target = "atlas MNI153"', 1))
    import warnings
    with warnings.catch_warnings(record=True) as W:
        warnings.simplefilter('always');  st = read_mi3d(T('reg_h.mi3d'))['header_crc']
    ok('covered by the headercrc: changing the target by hand warns', st == -1, st)

    # ---------------------------------------------------------------- ronda 5 (MI110): el renombrado POSIX
    if os.name == 'nt':
        print('-- the writer replaces a file another handle has open, if it shares the delete (MI110)')
        from ctypes import wintypes as WT
        k32 = C.WinDLL('kernel32', use_last_error=True)
        k32.CreateFileW.restype = WT.HANDLE
        k32.CreateFileW.argtypes = [WT.LPCWSTR, WT.DWORD, WT.DWORD, C.c_void_p, WT.DWORD, WT.DWORD, WT.HANDLE]
        k32.CloseHandle.argtypes = [WT.HANDLE]
        def hold(path, share):                     # GENERIC_READ, OPEN_EXISTING; share 4 = FILE_SHARE_DELETE, 1 = FILE_SHARE_READ
            return k32.CreateFileW(path, 0x80000000, share, None, 3, 0x80, None)
        a5 = np.asfortranarray(np.arange(4 * 3 * 2, dtype=np.int16).reshape(4, 3, 2))
        def write5(path):
            w = new_w(a5, b'int16');  rc = L.i3d_write(w, b(path));  e = L.i3d_wlast_error(w);  L.i3d_free(w);  return rc, e
        cwd0 = os.getcwd();  os.makedirs(T('cwd5'));  os.chdir(T('cwd5'))
        try:
            d5 = T('held');  os.makedirs(d5);  f5 = os.path.join(d5, 'x.i3d')
            open(f5, 'wb').close();  h = hold(f5, 4)
            rc, e = write5(f5)
            gotr = np.asarray(read_i3d(f5)['data']).reshape(a5.shape, order='F') if rc == 0 else None
            k32.CloseHandle(h)
            ok('a 0-byte file held open with FILE_SHARE_DELETE only (the reserve of convert_to_MI3D): replaced, the data read back, nothing else in the folder',
               rc == 0 and gotr is not None and np.array_equal(gotr, a5) and os.listdir(d5) == ['x.i3d'], (rc, e, os.listdir(d5)))
            ok('nothing landed in the current folder (a bare name in FileRenameInfoEx is relative to it)', os.listdir('.') == [], os.listdir('.'))
            open(f5, 'wb').close();  h = hold(f5, 1)
            rc, e = write5(f5)
            k32.CloseHandle(h)
            ok('held WITHOUT the delete shared: not replaced (cannotOpen "cannot replace"), the file as it was, no .part left',
               rc != 0 and b'cannot replace' in (e or b'') and os.path.getsize(f5) == 0 and os.listdir(d5) == ['x.i3d'], (rc, e, os.listdir(d5)))
            rc, e = write5('rel5.i3d')
            ok('a relative path: written where it says', rc == 0 and os.path.isfile(os.path.join(T('cwd5'), 'rel5.i3d')), (rc, e))
            # un destino de menos de 200 caracteres cuyo temporal pasa de 200 (fs_path le pone \\?\ solo
            # al temporal): con el destino abierto compartiendo el borrado, se sustituye igual
            base = os.path.join(T('mid5'), 'm')
            fm = base + 'm' * max(1, 195 - len(base) - len('\\x.i3d')) + '\\x.i3d'
            os.makedirs(os.path.dirname(fm));  open(fm, 'wb').close();  h = hold(fm, 4)
            rc, e = write5(fm)
            k32.CloseHandle(h)
            ok('a target of %d characters whose temporary passes 200, held open sharing the delete: replaced' % len(fm),
               len(fm) < 200 and rc == 0 and os.path.getsize(fm) > 0 and os.listdir(os.path.dirname(fm)) == ['x.i3d'], (len(fm), rc, e))
            dl = '\\\\?\\' + os.path.join(T('long5'), *(['d' * 60] * 4))
            os.makedirs(dl);  fl = os.path.join(dl, 'x' * 20 + '.i3d')
            r1, e1 = write5(fl);  r2, e2 = write5(fl)
            ok('a path longer than 260: written, and written again over itself', r1 == 0 and r2 == 0 and os.listdir(dl) == ['x' * 20 + '.i3d'], (r1, e1, r2, e2, len(fl)))
        finally:
            os.chdir(cwd0)

    # ---------------------------------------------------------------- la auditoria 2026-12-24
    print('-- the numbers of a set are those of the reader (ZC112 / ZD107)')
    make_i3d(T('n6.i3d'), 1, 'nums', 8.0)
    for v, good in (('0x10', False), ('1e999', False), ('1_0', False), ('infinity1', False), ('nan', True), ('inf', True), ('-inf', True), ('1 nan -2.5', True)):
        rc = L.i3d_edit(b(T('n6.i3d')), b(T('n6o.i3d')), b('set info.V = ' + v))
        if good:
            g6 = np.atleast_1d(np.asarray(read_i3d(T('n6o.i3d'))['info']['V'], dtype=float)) if rc == 0 else None
            ok('set info.V = %s: written, read back' % v, rc == 0 and np.array_equal(g6, np.array([float(x) for x in v.split()]), equal_nan=True), (rc, err(L, 'i3d'), g6))
        else:
            ok('set info.V = %s: badScript' % v, rc != 0 and err(L, 'i3d')[1] == 'badScript', (rc, err(L, 'i3d')))

    print('-- dimensions whose product overflows (ZC114), without reading a byte')
    a6 = np.zeros(4, np.uint8)
    for name, f, dims, ident in (('set_data', L.i3d_set_data, (2, 2, 1, 1, 2**62 + 1), b'badData'), ('set_data', L.i3d_set_data, (2**32, 2**32, 1), b'badData'),
                                 ('set_thumbnail', L.i3d_set_thumbnail, (2**32, 2**32), b'badInput'), ('set_thumbnail', L.i3d_set_thumbnail, (2, 2, 1, 2**62 + 1), b'badInput')):
        w = L.i3d_new();  rc = f(w, a6.ctypes.data, b'uint8', len(dims), (I64 * len(dims))(*dims))
        ok('%s %s: %s' % (name, dims, ident.decode()), rc != 0 and L.i3d_wlast_error_id(w) == ident, (rc, L.i3d_wlast_error(w)))
        L.i3d_free(w)

    print('-- a PNG that inflates far beyond its image (ZC108)')
    import struct, zlib
    def png6(idat):
        ch = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
        return b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', 8, 8, 8, 0, 0, 0, 0)) + ch(b'IDAT', zlib.compress(idat, 9)) + ch(b'IEND', b'')
    row6 = b''.join(b'\0' + bytes(range(8 * y, 8 * y + 8)) for y in range(8))
    for name, idat, good in (('its own size', row6, True), ('50 MB', row6 + bytes(50 * 1000 * 1000), False)):
        png = png6(idat)
        open(T('p6.i3d'), 'wb').write(b'I3D01\nX = 0.0 1.0\nY = 0.0\nZ = 0.0\nT = 0.0\ndata = <raw uint8 @0:1>\nthumbnail = <png uint8 {8 8} @2:%d>\n---\n' % (1 + len(png)) + b'\1\2' + png)
        h = L.i3d_open(b(T('p6.i3d')));  t6 = np.zeros((8, 8), np.uint8, order='F')
        rc = L.i3d_thumbnail_read(h, t6.ctypes.data, t6.nbytes) if h else -9
        ok('an 8x8 PNG whose IDAT inflates to %s: %s' % (name, 'read' if good else 'refused'), (rc == 0 and np.array_equal(t6, np.arange(64).reshape(8, 8))) if good else rc not in (0, -9), (rc, h))
        if h: L.i3d_close(h)

    print('-- at most 100 000 members (ZC109)')
    make_i3d(T('m7.i3d'), 1, 'one', 8.0)
    def arr(names): return (S * len(names))(*[b(x) for x in names])
    f7 = arr([T('m7.i3d')] * 100000)
    assert M.mi3d_write_files(b(T('c7.mi3d')), 1, f7, None, 0, None, 0) == 0
    r7 = raw(T('c7.mi3d'));  first = I(0)
    rc = M.mi3d_append(b(T('c7.mi3d')), 100000, f7, None, 0, None, 0, C.byref(first))
    ok('append up to 100 001: badInput, the container as it was', rc != 0 and err(M, 'mi3d')[1] == 'badInput' and raw(T('c7.mi3d')) == r7, (rc, err(M, 'mi3d')))
    f8 = arr([T('m7.i3d')] * 100001)
    rc = M.mi3d_write_files(b(T('c8.mi3d')), 100001, f8, None, 0, None, 0)
    ok('write 100 001: badInput, nothing written', rc != 0 and err(M, 'mi3d')[1] == 'badInput' and not os.path.exists(T('c8.mi3d')), (rc, err(M, 'mi3d')))

    if os.name == 'nt':
        print('-- the .lock (ZC101)')
        import threading, time
        def lock(path):                            # como otro proceso: sin compartir, se borra al cerrar
            h = k32.CreateFileW(path + '.lock', 0xC0000000, 0, None, 4, 0x04000100, None)
            assert h not in (None, WT.HANDLE(-1).value), C.get_last_error()
            return h
        os.makedirs(T('lk'));  A8, B8, X8 = (os.path.join(T('lk'), n) for n in ('a.mi3d', 'b.mi3d', 'x.mi3d'))
        two = arr([T('m7.i3d')] * 2);  one = arr([T('m7.i3d')])
        for p8 in (A8, B8): assert M.mi3d_write_files(b(p8), 2, two, None, 0, None, 0) == 0
        def in_time(fn, secs=20):                  # (rc, segundos, error) de fn en otro hilo; None: no ha acabado
            res = []
            def go(): t0 = time.time();  rc = fn();  res.append((rc, time.time() - t0, err(M, 'mi3d')))
            th = threading.Thread(target=go, daemon=True);  th.start();  return res, th
        o21 = (I * 2)(2, 1)
        OPS = (('write',     lambda s, d: M.mi3d_write_files(b(d), 1, one, None, 0, None, 0)),
               ('append',    lambda s, d: M.mi3d_append(b(d), 1, one, None, 0, None, 0, C.byref(I(0)))),
               ('anonymize', lambda s, d: M.mi3d_anonymize(b(s), b(d), b'hidden *', None)),
               ('edit',      lambda s, d: M.mi3d_edit(b(s), b(d), 1, b'set info.K = 1.0', None)),
               ('reorder',   lambda s, d: M.mi3d_reorder(b(s), b(d), 2, o21, None)))
        for name, fn in OPS:
            for what, s8, d8, held in (('dst', A8, B8, B8), ('src', A8, B8, A8), ('in place', B8, B8, B8)):
                if name in ('write', 'append') and what != 'dst': continue
                assert M.mi3d_write_files(b(B8), 2, two, None, 0, None, 0) == 0
                h = lock(held);  was = raw(B8)
                res, th = in_time(lambda: fn(s8, d8));  th.join(0.6)
                waited = not res and raw(B8) == was
                k32.CloseHandle(h);  th.join(20)
                ok('%s waits for the lock of %s, and then writes' % (name, what), waited and res and res[0][0] == 0 and raw(B8) != was, (waited, res))
        # el mismo fichero escrito de otra forma: un solo lock, no se espera a si mismo
        res, th = in_time(lambda: M.mi3d_edit(b(A8), b(os.path.join(T('lk'), '.', 'A.MI3D')), 1, b'set info.K = 2.0', None));  th.join(10)
        ok('src and dst the same file, spelled differently: no wait for itself', res and res[0][0] == 0 and res[0][1] < 5, res)
        # de A a B y de B a A a la vez: el mismo orden de los dos locks
        def many(s8, d8): return lambda: max(M.mi3d_edit(b(s8), b(d8), 1, b'set info.K = 3.0', None) for _ in range(15))
        r1, t1 = in_time(many(A8, B8));  r2, t2 = in_time(many(B8, A8));  t1.join(25);  t2.join(25)
        ok('A to B and B to A at once: no deadlock', r1 and r2 and r1[0][0] == 0 and r2[0][0] == 0, (r1, r2))
        # sin poder crear el .lock (hay una carpeta con ese nombre): de src se lee igual; dst, cannotOpen
        os.makedirs(A8 + '.lock')
        rc = M.mi3d_edit(b(A8), b(X8), 1, b'set info.K = 4.0', None)
        ok('no lock can be made for src: read all the same', rc == 0 and os.path.isfile(X8), (rc, err(M, 'mi3d')))
        was = raw(A8);  rc = M.mi3d_edit(b(A8), b(A8), 1, b'set info.K = 5.0', None)
        ok('no lock can be made for dst: cannotOpen, the file as it was', rc != 0 and err(M, 'mi3d')[1] == 'cannotOpen' and raw(A8) == was, (rc, err(M, 'mi3d')))
        os.rmdir(A8 + '.lock')
        ok('no .lock, nor temporary, left', sorted(os.listdir(T('lk'))) == ['a.mi3d', 'b.mi3d', 'x.mi3d'], os.listdir(T('lk')))
finally:
    shutil.rmtree(TMP, ignore_errors=True)

print('%d failed' % len(fails))
sys.exit(1 if fails else 0)
