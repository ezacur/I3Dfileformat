# El contenedor .mi3d (SPEC 14), leido por los DOS lectores: la DLL de C++ (por
# ctypes) y el de referencia en Python. Contenedores hechos a mano con ficheros
# de out_roundtrip como miembros (en texto, con parte <hidden>, I3Db), buenos y
# malos.
#
#   python check_mi3d.py [--fixtures DIR]   DIR: los .i3d de check_roundtrip (por defecto
#                                           tests\out_roundtrip, que ya no esta en git: 2026-12-28, ZE105)
#   python check_mi3d.py DIR                 solo los .mi3d de DIR, leidos por los dos lectores
#
# Un miembro bueno se compara con su .i3d ORIGINAL leido por el mismo lector:
# data, rejillas, entradas y cabecera. Un caso malo dice el identificador que
# tiene que dar la DLL y una frase del mensaje de Python.
# Todo en un directorio temporal que se borra al terminar.
import sys, os, re, zlib, tempfile, shutil
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import i3d_ctypes
from read_i3d import read_i3d, read_mi3d, _unhide, SEED_HIDDEN, MULT_HIDDEN

HERE = os.path.dirname(os.path.abspath(__file__))
ARGS = sys.argv[1:]
SRC = os.path.join(HERE, 'out_roundtrip')
if '--fixtures' in ARGS:
    q = ARGS.index('--fixtures')
    if q + 1 >= len(ARGS): sys.exit('check_mi3d.py: --fixtures needs a folder')
    SRC = ARGS[q + 1];  del ARGS[q:q + 2]
# un .i3d en texto, uno con parte <hidden> y uno I3Db
FILES = ['int16_rot_canon.i3d', 'double_tensor_hidden.i3d', 'single_rgb_chunked.i3d', 'int16_rot_hidden.i3d']
gone = [f for f in FILES if not os.path.isfile(os.path.join(SRC, f))]
if gone: sys.exit('check_mi3d.py: no %s in %s: run check_roundtrip( DIR ) in MATLAB and give that DIR with --fixtures (run_all does)' % (', '.join(gone), SRC))
RAW = {f: open(os.path.join(SRC, f), 'rb').read() for f in FILES}
assert RAW['int16_rot_hidden.i3d'][:4] == b'I3Db'

def hidepart(lines):
    # SPEC 1.2: zlib, el flujo AL REVES, XOR con las constantes de <hidden>
    z = zlib.compress(('\n'.join(lines) + '\n').encode('utf-8'), 9)
    return _unhide(z[::-1], SEED_HIDDEN, MULT_HIDDEN)

def mi3d(members, lines=(), hidden=None, sep=True, fill=b'', magic='MI3D', order=None, form='ab', crc=None, cut=0):
    # members: [(n, bytes)] (bytes None: 'i3d(n) = <missing>'); lines: mas lineas
    # de cabecera; hidden: lineas de la parte <hidden>, su bloque el ULTIMO (SPEC
    # 14.3); sep: los separadores del escritor amable; fill: bytes entre miembros
    # (el lector no los mira); order: el orden de las lineas i3d; form: 'ab',
    # 'plus' (@a+n) o 'eof' (el ultimo @a:EOF); crc: {n: crc}; cut: bytes de menos
    # en la longitud declarada del miembro 1
    B, L = b'', {}
    for n, b in members:
        if b is None: L[n] = 'i3d(%d) = <missing>' % n; continue
        if sep: B += b'****** # member %d\n' % n
        B += fill
        a = len(B); B += b; B += b'\n++++++\n' if sep else fill
        ln = len(b) - (cut if n == members[0][0] else 0)
        d = '@%d:%d' % (a, a + ln - 1) if form == 'ab' else '@%d+%d' % (a, ln)
        if form == 'eof' and n == members[-1][0] and not sep and not fill: d = '@%d:EOF' % a
        if crc and n in crc: d += ' crc %08x' % crc[n]
        L[n] = 'i3d(%d) = <i3d %s>' % (n, d)
    keys = order or list(L)
    H = [L[k] for k in keys] + list(lines)
    if hidden is not None:
        # '{n}' en hidden: la linea i3d(n), que va DENTRO de la parte oculta
        hp = hidepart([L[int(h[1:-1])] if h.startswith('{') else h for h in hidden])
        H.append('header = <hidden @%d:%d>' % (len(B), len(B) + len(hp) - 1))
        B += hp
    return ('\n'.join([magic] + H) + '\n---\n').encode('utf-8') + B

def agree(dn):
    # python check_mi3d.py DIR: cada .mi3d de DIR (los de tests/check_mi3d.m),
    # por la DLL y por Python, miembro a miembro, iguales entre si
    bad = 0
    for f in sorted(os.listdir(dn)):
        if not f.endswith('.mi3d'): continue
        p = os.path.join(dn, f)
        try:
            M, C = i3d_ctypes.MI3DFile(p), read_mi3d(p)
            assert M.count() == C['N'], 'N'
            assert [e[0] for e in M.entries()] == [e[0] for e in C['entries']], 'entries'
            for n in range(1, C['N'] + 1):
                if n not in C['members']:
                    assert M.present(n) == 0 and read_mi3d(p, n) is None, 'hole %d' % n
                    continue
                assert M.range(n) == C['members'][n][:2], 'range %d' % n
                I, J = read_mi3d(p, n), M.member(n)
                assert I['data'].dtype == J.dtype() and np.array_equal(I['data'], J.data(), equal_nan=True), 'data %d' % n
                for g in 'XYZT': assert np.array_equal(I[g], J.grid(g)), '%s %d' % (g, n)
                assert [e[0] for e in I['entries']] == [e[0] for e in J.entries()], 'entries %d' % n
            print('  ok   %s: %d members' % (f, C['N']))
        except Exception as e:
            print('  FAIL %s: %s' % (f, e)); bad += 1
    print('%d failed' % bad)
    return bad

if ARGS: sys.exit(1 if agree(ARGS[0]) else 0)

TMP = tempfile.mkdtemp(prefix='mi3d_')
fails = []

def put(name, b):
    p = os.path.join(TMP, re.sub(r'[^A-Za-z0-9_.]', '_', name)); open(p, 'wb').write(b); return p

def same(I, J, what):
    # dos lecturas iguales (las de Python: dicts; las de la DLL: I3DFile)
    if isinstance(I, dict):
        assert I['data'].dtype == J['data'].dtype and np.array_equal(I['data'], J['data'], equal_nan=True), what + ': data'
        for g in 'XYZT': assert np.array_equal(I[g], J[g]), what + ': ' + g
        assert I['entries'] == J['entries'], what + ': entries'
    else:
        assert np.array_equal(I.data(), J.data(), equal_nan=True), what + ': data'
        for g in 'XYZT': assert np.array_equal(I.grid(g), J.grid(g)), what + ': ' + g
        assert I.entries() == J.entries(), what + ': entries'
        assert I.header() == J.header(), what + ': header'

def check_members(p, want):
    # want: {n: fichero de out_roundtrip | None (hueco)}; N = max(want)
    N = max(want, default=0)
    M = i3d_ctypes.MI3DFile(p)
    assert M.count() == N, 'cpp: N = %d, not %d' % (M.count(), N)
    C = read_mi3d(p)
    assert C['N'] == N, 'py: N = %d, not %d' % (C['N'], N)
    for n in range(1, N + 1):
        f = want.get(n)
        assert M.present(n) == (f is not None), 'cpp: present(%d)' % n
        if f is None:
            assert read_mi3d(p, n) is None, 'py: a hole is None'
            try: M.member(n); raise AssertionError('cpp: a hole opened')
            except i3d_ctypes.I3DCError as e: assert e.ident == 'missingMember', 'cpp: a hole gives ' + e.ident
            continue
        # el miembro, byte a byte el original
        a, L = M.range(n)
        assert open(p, 'rb').read()[a:a + L] == RAW[f], 'member %d is not byte for byte %s' % (n, f)
        assert C['members'][n][:2] == (a, L), 'py and cpp disagree on the range of %d' % n
        same(read_mi3d(p, n), read_i3d(os.path.join(SRC, f)), 'py member %d' % n)
        same(M.member(n), i3d_ctypes.I3DFile(os.path.join(SRC, f)), 'cpp member %d' % n)
    for n in (0, N + 1):
        assert M.present(n) == -1, 'cpp: present(%d) out of range' % n
        try: read_mi3d(p, n); raise AssertionError('py: member %d opened' % n)
        except Exception as e: assert 'badIndex' in str(e), 'py: %s' % e
        try: M.member(n); raise AssertionError('cpp: member %d opened' % n)
        except i3d_ctypes.I3DCError as e: assert e.ident == 'badIndex', 'cpp: %d gives %s' % (n, e.ident)
    M.close()
    return C

def ok(name, b, want, extra=None):
    try:
        p = put(name + '.mi3d', b)
        C = check_members(p, want)
        if extra: extra(p, C)
        print('  ok   ' + name)
    except Exception as e:
        print('  FAIL ' + name + ': ' + str(e)); fails.append(name)

def bad(name, b, ident, phrase, n=None):
    # n None: falla el CONTENEDOR al abrir; n: abre, y falla el miembro n
    p = put(name + '.mi3d', b)
    got = []
    try:
        M = i3d_ctypes.MI3DFile(p)
        if n is not None:
            F = M.member(n); F.data(); F.thumbnail()
        got.append('cpp: opened')
    except i3d_ctypes.I3DCError as e:
        got.append('cpp: ok' if e.ident == ident else 'cpp: ' + str(e))
    try:
        C = read_mi3d(p, n)
        if n is not None: C['data']
        got.append('py: opened')
    except Exception as e:
        got.append('py: ok' if phrase in str(e) else 'py: ' + str(e))
    good = got == ['cpp: ok', 'py: ok']
    print(('  ok   ' if good else '  FAIL ') + name + ('' if good else '  ' + '  '.join(got)))
    if not good: fails.append(name)

R = [RAW[f] for f in FILES]
W3 = {1: FILES[0], 2: FILES[1], 3: FILES[3]}

print('-- good')
ok('three', mi3d([(1, R[0]), (2, R[1]), (3, R[3])]), W3)
ok('no separators', mi3d([(1, R[0]), (2, R[1]), (3, R[3])], sep=False), W3)
ok('anything between', mi3d([(1, R[0]), (2, R[1]), (3, R[3])], fill=b'\x00\xffMI3D I3D\n---\n' * 3), W3)
ok('lines in any order', mi3d([(1, R[0]), (2, R[1]), (3, R[3])], order=[3, 1, 2]), W3)
ok('@a+n', mi3d([(1, R[0]), (2, R[1]), (3, R[3])], form='plus'), W3)
ok('@a:EOF', mi3d([(1, R[0]), (2, R[3])], sep=False, form='eof'), {1: FILES[0], 2: FILES[3]})
ok('holes', mi3d([(1, R[0]), (3, R[2]), (5, None)]), {1: FILES[0], 2: None, 3: FILES[2], 4: None, 5: None})
ok('one member, first is a hole', mi3d([(2, R[1])]), {1: None, 2: FILES[1]})
ok('crc', mi3d([(1, R[0]), (2, R[1])], crc={1: zlib.crc32(R[0]), 2: zlib.crc32(R[1])}), {1: FILES[0], 2: FILES[1]})
ok('empty container', b'MI3D  # nothing yet\n---\n', {})

def summary(p, C):
    # la parte <hidden> se lee en su sitio; el resumen es solo entradas
    keys = [e[0] for e in C['entries']]
    assert keys == ['i3d', 'i3d', 'info.StudyDate', 'header', 'i3d', 'info.PatientName'], keys
    Mk = [e[0] for e in i3d_ctypes.MI3DFile(p).entries()]
    assert Mk == keys, 'cpp entries %s' % Mk
    # el volcado no muestra la parte oculta
    assert 'PatientName' not in i3d_ctypes.MI3DFile(p).header() and 'PatientName' not in C['header']
ok('hidden part, with a member in it', mi3d([(1, R[0]), (2, R[1]), (3, R[3])], order=[1, 2],
   lines=['', '# -- common to every stack', 'info.StudyDate = "20250308"'],
   hidden=['{3}', 'info.PatientName = "A^B"']), W3, summary)

def crlf():
    b = mi3d([(1, R[0]), (2, R[1])])
    h, rest = b.split(b'\n---\n', 1)
    return h.replace(b'\n', b'\r\n') + b'\r\n---\r\n' + rest
ok('CRLF header', crlf(), {1: FILES[0], 2: FILES[1]})

print('-- bad container')
G = [(1, R[0]), (2, R[1])]
bad('magic MI3D 0.1', mi3d(G, magic='MI3D 0.1'), 'badMagic', 'badMagic')
bad('a space before MI3D', b' ' + mi3d(G), 'badMagic', 'badMagic')
bad('an .i3d opened as .mi3d', R[0], 'badMagic', 'badMagic')
bad('an I3Db opened as .mi3d', R[3], 'badMagic', 'badMagic')
bad('no terminator', b'MI3D\ni3d(1) = <missing>\n--\n', 'badHeader', 'terminator')
for sub in ['', '()', '(0)', '(1:2)', '(end)', '(+1)', '(1,1)', '( )', '(1234567890)']:
    b = mi3d(G).replace(b'i3d(1)', b'i3d' + sub.encode(), 1)
    bad('i3d%s' % (sub or ' without ( )'), b, 'badSubscript', 'badSubscript')
bad('repeated i3d(1)', mi3d(G).replace(b'i3d(2)', b'i3d(1)', 1), 'badHeader', 'repeated')
bad('i3d(1) and a <missing> 1', mi3d(G, lines=['i3d(1) = <missing>']), 'badHeader', 'repeated')
bad('<zlib> as a member', mi3d(G).replace(b'<i3d @', b'<zlib @', 1), 'badDescriptor', 'badDescriptor')
bad('a type', mi3d(G).replace(b'<i3d @', b'<i3d uint8 @', 1), 'badDescriptor', 'badDescriptor')
bad('a path', mi3d(G).replace(b'<i3d @', b'<i3d "x.i3d" @', 1), 'badDescriptor', 'badDescriptor')
bad('no length', mi3d([(1, R[0])], lines=['i3d(2) = <i3d @0>']), 'badDescriptor', 'badDescriptor')
bad('no offset', mi3d([(1, R[0])], lines=['i3d(2) = <i3d>']), 'badDescriptor', 'badDescriptor')
bad('<missing @0:3>', mi3d([(1, R[0])], lines=['i3d(2) = <missing @0:3>']), 'badDescriptor', 'badDescriptor')
bad('<missing crc>', mi3d([(1, R[0])], lines=['i3d(2) = <missing crc 00000000>']), 'badDescriptor', 'badDescriptor')
bad('past the end', mi3d([(1, R[0])], lines=['i3d(2) = <i3d @0:99999999>']), 'truncated', 'truncated')
bad('repeated info key', mi3d(G, lines=['info.a = 1', 'info.a = 2']), 'badHeader', 'repeated')
bad('info.a(1)', mi3d(G, lines=['info.a(1) = 1']), 'badHeader', 'only data')
bad('two header', mi3d(G, lines=['header = <hidden @0:3>'], hidden=['info.a = 1']), 'badHeader', 'repeated')

print('-- bad member')
bad('member is a .mi3d', mi3d([(1, R[0]), (2, mi3d([(1, R[0])]))]), 'badBlock', 'one level', n=2)
bad('member is garbage', mi3d([(1, R[0]), (2, b'hello\n---\n')]), 'badMagic', 'badMagic', n=2)
bad('member window cuts the header', mi3d([(1, R[0][:R[0].index(b'\n---\n') + 2])]), 'badHeader', 'terminator', n=1)
bad('member window cuts the binary', mi3d([(1, R[0])], cut=7), 'truncated', 'truncated', n=1)
bad('I3Db member cut', mi3d([(1, R[3])], cut=len(R[3]) - 20), 'truncated', 'truncated', n=1)
bad('bad crc', mi3d(G, crc={2: zlib.crc32(R[1]) ^ 1}), 'badCRC', 'badCRC', n=2)

def mi3d_as_i3d():
    p = put('as_i3d.mi3d', mi3d(G)); got = []
    try: i3d_ctypes.I3DFile(p); got.append('cpp: opened')
    except i3d_ctypes.I3DCError as e: got.append('cpp: ok' if e.ident == 'badMagic' else 'cpp: ' + str(e))
    try: read_i3d(p); got.append('py: opened')
    except Exception as e: got.append('py: ok' if 'badMagic' in str(e) else 'py: ' + str(e))
    good = got == ['cpp: ok', 'py: ok']
    print(('  ok   ' if good else '  FAIL ') + 'a .mi3d opened as .i3d' + ('' if good else '  ' + '  '.join(got)))
    if not good: fails.append('mi3d as i3d')
mi3d_as_i3d()

# un miembro Lazy: su ruta relativa es del directorio del CONTENEDOR (SPEC 14.2)
def lazy():
    import pydicom
    from pydicom.dataset import Dataset, FileMetaDataset
    from pydicom.uid import ExplicitVRLittleEndian, generate_uid
    ni, nj = 6, 5
    v = (np.arange(ni * nj, dtype='<u2') * 7).reshape(nj, ni)
    meta = FileMetaDataset(); meta.MediaStorageSOPClassUID = '1.2.840.10008.5.1.4.1.1.4'
    meta.MediaStorageSOPInstanceUID = generate_uid(); meta.TransferSyntaxUID = ExplicitVRLittleEndian
    ds = Dataset(); ds.file_meta = meta; ds.SOPClassUID = meta.MediaStorageSOPClassUID
    ds.SOPInstanceUID = meta.MediaStorageSOPInstanceUID; ds.Modality = 'MR'; ds.Rows = nj; ds.Columns = ni
    ds.SamplesPerPixel = 1; ds.PhotometricInterpretation = 'MONOCHROME2'
    ds.BitsAllocated = 16; ds.BitsStored = 16; ds.HighBit = 15; ds.PixelRepresentation = 0
    ds.PixelData = v.tobytes()
    os.makedirs(os.path.join(TMP, 'dcm'), exist_ok=True)
    ds.save_as(os.path.join(TMP, 'dcm', 'a.dcm'), enforce_file_format=True)
    m = ('I3D\nX = 0.0 : 1.0 : 5.0\nY = 0.0 : 1.0 : 4.0\nZ = 0.0\nT = 0.0\n'
         '$DICOMDIR$ = "."\n'      # SPEC 4 (2026-11-30, DF127): $DICOMDIR$, relativo al contenedor
         'data = <dicom uint16 "$DICOMDIR$/dcm/a.dcm">\n---\n').encode()
    p = put('lazy.mi3d', mi3d([(1, R[0]), (2, m)]))
    want = v.T.reshape(ni, nj, 1, 1)
    got = []
    try: got.append(np.array_equal(i3d_ctypes.MI3DFile(p).member(2).data(), want))
    except Exception as e: got.append('cpp: %s' % e)
    try: got.append(np.array_equal(read_mi3d(p, 2)['data'], want))
    except Exception as e: got.append('py: %s' % e)
    good = got == [True, True]
    print(('  ok   ' if good else '  FAIL ') + 'Lazy member, path relative to the container' + ('' if good else '  %s' % got))
    if not good: fails.append('lazy')
lazy()


# -- escribir (mi3d.dll): un texto malo NO puede dejar ilegible un .mi3d que era valido
# (auditoria 2026-11-07: append/remove/compact reescriben la cabecera en su sitio); y las
# notas (SPEC 14.7), que solo probaba MATLAB
def writing():
    import ctypes as C
    M = i3d_ctypes._mlib()
    S, P = C.c_char_p, C.POINTER(C.c_char_p)
    M.mi3d_write_files.argtypes = [S, C.c_int, P, P, C.c_int64, S, C.c_int]
    M.mi3d_append.argtypes = [S, C.c_int, P, P, C.c_int64, S, C.c_int, C.POINTER(C.c_int)]
    M.mi3d_remove.argtypes = [S, C.c_int, C.POINTER(C.c_int), S]
    M.mi3d_compact.argtypes = [S, C.c_int, C.c_int64, S]
    M.mi3d_new.restype = C.c_void_p
    M.mi3d_free.argtypes = [C.c_void_p]
    M.mi3d_add_stack.argtypes = [C.c_void_p, S]
    M.mi3d_set_data.argtypes = [C.c_void_p, C.c_void_p, S, C.c_int, C.POINTER(C.c_int64)]
    M.mi3d_set_note.argtypes = [C.c_void_p, C.c_int, S]
    M.mi3d_write.argtypes = [C.c_void_p, S]
    M.mi3d_wlast_error_id.restype = S;  M.mi3d_wlast_error_id.argtypes = [C.c_void_p]
    arr = lambda L: (S * len(L))(*L)
    src = [os.path.join(SRC, f).encode() for f in FILES[:2]]
    p = os.path.join(TMP, 'w.mi3d');  pb = p.encode()

    def check(name, cond, extra=''):
        print(('  ok   ' if cond else '  FAIL ') + name + ('' if cond else '  ' + str(extra)))
        if not cond: fails.append(name)

    def readable():
        try:
            m = i3d_ctypes.MI3DFile(p); n = m.count(); h = m.header(); m.close()
            read_mi3d(p); return n, h
        except Exception as e: return None, str(e)

    def refused(name, rc, ident):
        got = M.mi3d_last_error_id(None).decode()
        return rc != 0 and got == ident, 'rc %d, %s' % (rc, got)

    rc = M.mi3d_write_files(pb, 2, arr(src), None, 0, b'first\nline', 0)
    n, h = readable()
    check('write_files: a comment with LF is one line', rc == 0 and n == 2 and h.startswith('MI3D  # first line\n'), (rc, h[:40] if h else n))

    first = C.c_int(0)
    rc = M.mi3d_append(pb, 1, arr(src[:1]), None, 0, b'hello\nboom', 0, C.byref(first))
    n, h = readable()
    check('append: a comment with LF, still readable', rc == 0 and n == 3 and h.startswith('MI3D  # hello boom\n'), (rc, n))

    before = open(p, 'rb').read()
    rc = M.mi3d_append(pb, 1, arr(src[:1]), arr([b'ca\xf1a']), 0, None, 0, C.byref(first))
    ok_, why = refused('append latin-1 tag', rc, 'badInput')
    check('append: a Latin-1 tag is badInput, file untouched', ok_ and open(p, 'rb').read() == before and readable()[0] == 3, why)

    rc = M.mi3d_remove(pb, 1, (C.c_int * 1)(2), b'\r\x01gone')
    n, h = readable()
    check('remove: control characters in the comment, still readable', rc == 0 and n == 3 and h.startswith('MI3D  #   gone\n'), (rc, n))

    before = open(p, 'rb').read()
    rc = M.mi3d_compact(pb, 1, 0, b'caf\xe9')
    ok_, why = refused('compact latin-1 comment', rc, 'badInput')
    check('compact: a Latin-1 comment is badInput, file untouched', ok_ and open(p, 'rb').read() == before, why)

    # notas: escritas desde memoria, conservadas por remove, renumeradas por compact
    q = os.path.join(TMP, 'notes.mi3d');  qb = q.encode()
    d = np.arange(24, dtype=np.uint8);  dims = (C.c_int64 * 4)(2, 3, 4, 1)
    m = M.mi3d_new()
    for k in range(3):
        M.mi3d_add_stack(m, b'tag%d' % (k + 1));  M.mi3d_set_data(m, d.ctypes.data, b'uint8', 4, dims)
    rcs = [M.mi3d_set_note(m, 0, b'my notes'), M.mi3d_set_note(m, 1, b' 5  SA cine  10:00:01\n 6  ~        10:02:03'),
           M.mi3d_set_note(m, 3, b'third')]
    bad_n = M.mi3d_set_note(m, 4, b'x');      id_n = M.mi3d_wlast_error_id(m).decode()
    rc = M.mi3d_write(m, qb);  M.mi3d_free(m)
    hq = i3d_ctypes.MI3DFile(q).header()
    want = ['# -- my notes', '#  i3d(1)   5  SA cine  10:00:01', '#           6  ~        10:02:03', '#  i3d(3)  third']
    check('notes: written under the i3d(n) lines', rcs == [0, 0, 0] and rc == 0 and all(w in hq.split('\n') for w in want), hq[:300])
    check('notes: mi3d_set_note of a member not begun is badInput', bad_n != 0 and id_n == 'badInput', (bad_n, id_n))
    M.mi3d_remove(qb, 1, (C.c_int * 1)(1), None)
    h2 = i3d_ctypes.MI3DFile(q).header().split('\n')
    check('notes: remove keeps the others', '#  i3d(3)  third' in h2 and not any('SA cine' in l for l in h2), h2[:12])
    M.mi3d_compact(qb, 1, 0, None)
    h3 = i3d_ctypes.MI3DFile(q).header().split('\n')
    check('notes: compact renumbers them with the member', '#  i3d(2)  third' in h3 and '# -- my notes' in h3, h3[:12])
    m = M.mi3d_new();  M.mi3d_add_stack(m, b'x');  M.mi3d_set_data(m, d.ctypes.data, b'uint8', 4, dims)
    M.mi3d_set_note(m, 1, b'caf\xe9')
    r = os.path.join(TMP, 'latin.mi3d');  rc = M.mi3d_write(m, r.encode());  idw = M.mi3d_wlast_error_id(m).decode();  M.mi3d_free(m)
    check('notes: a Latin-1 note is badInput, no file', rc != 0 and idw == 'badInput' and not os.path.exists(r), (rc, idw))
writing()

shutil.rmtree(TMP, ignore_errors=True)
print('%d failed' % len(fails))
sys.exit(1 if fails else 0)
