# Pruebas de 'i3dtool anonymize' (cpp/i3d_edit.cpp) con el lector de REFERENCIA en
# Python (read_i3d.py), que no comparte codigo con el C++:
#
#   python tests/check_anonymize.py <i3dtool.exe> <carpeta de trabajo> <.i3d / .mi3d ...>
#
# De cada fichero, con varios perfiles (todo oculto, todo a la vista, el e11, quitar
# unas claves), comprueba que el resultado
#   - lo lee el lector de referencia, con los MISMOS datos (bit a bit), rejillas,
#     transform y thumbnail;
#   - tiene las mismas info.* con el mismo valor, menos las que se quitan;
#   - tiene cada info.* en la parte que dice el perfil (a la vista: en el texto de
#     la cabecera; oculta: en el bloque <hidden>);
#   - es estable: anonimizar otra vez con el mismo perfil da los mismos bytes (con
#     un --comment fijo: sin el, la primera linea de un .mi3d lleva la hora);
#   - y que ir y volver (todo oculto -> todo a la vista) deja lo mismo a la vista.
# Para un .mi3d, lo mismo miembro a miembro, y el resumen del contenedor.
import os, re, sys, shutil, subprocess, filecmp
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import read_i3d as R

TOOL, WORK, FILES = os.path.abspath(sys.argv[1]), sys.argv[2], sys.argv[3:]
os.makedirs(WORK, exist_ok=True)
fails = 0
def bad(msg):
    global fails
    fails += 1
    print('  FAIL', msg)

def run(*a):
    r = subprocess.run([TOOL] + list(a), capture_output=True, text=True, encoding='utf-8')
    if r.returncode != 0: raise RuntimeError('i3dtool %s: %s%s' % (' '.join(a), r.stdout, r.stderr))
    return r.stdout

def put(name, text):
    p = os.path.join(WORK, name)
    open(p, 'w', encoding='utf-8').write(text)
    return p

PROFILES = {
    'allhidden':  'hidden *\n',
    'allvisible': 'visible *\n',
    'e11':        'e11',
    'remove':     'remove PatientName\nremove /^Patient(ID|BirthDate)$/\nremove planes.*\nhidden *Date\nkeep *\n',
}

def visible_keys(raw):
    # las claves info.* del texto de la cabecera tal cual (sin desplegar <hidden>)
    if raw[:4] == b'I3Db': return None
    text, _ = R._split_header(raw)
    return {e[0] for e in R._entries(text) if e[0].startswith('info.')}

def members(path):
    raw = open(path, 'rb').read()
    if raw[:4] != b'MI3D': return {0: raw}
    C = R._container(raw)
    return {n: raw[a:a + L] for n, (a, L, _) in C['members'].items()}

def read_member(raw, path):
    return R._read(raw, path, None)

def same_data(I, J, what):
    for k in 'XYZT':
        if not np.array_equal(I[k], J[k]): bad('%s: grid %s' % (what, k))
    if not np.array_equal(I['transform'], J['transform']): bad(what + ': transform')
    if I['data'].dtype != J['data'].dtype or not np.array_equal(I['data'], J['data'], equal_nan=True): bad(what + ': data')
    if ('thumbnail' in I) != ('thumbnail' in J) or ('thumbnail' in I and not np.array_equal(I['thumbnail'], J['thumbnail'])): bad(what + ': thumbnail')

def raw_infos(I):
    return {k: v for k, _, v in I['entries'] if k.startswith('info.')}

def rule(profile_text, key):
    # la decision del perfil, aqui en Python, para comprobar donde queda cada clave
    for ln in profile_text.splitlines():
        ln = ln.strip()
        if not ln or ln.startswith('#'): continue
        act, pat = ln.split(None, 1)
        if pat.startswith('/'): pat = pat[:pat.index('/', 1) + 1]
        else: pat = pat.split('#')[0].strip()
        if act == 'notes': continue
        var = key.startswith('$')
        if pat.startswith('/'):
            if var and '\\$' not in pat: continue
            if re.search(pat[1:-1], key): return act
            continue
        if var != pat.startswith('$'): continue
        rx = '^' + ''.join('.*' if c == '*' else '.' if c == '?' else re.escape(c) for c in pat) + '$'
        if re.match(rx, key): return act
    return 'keep'

for f in FILES:
    print(f)
    base = os.path.basename(f)
    ext = os.path.splitext(f)[1]
    src = members(f)
    for name, prof in PROFILES.items():
        ptext = open(run('profile', 'e11') and os.path.join(os.path.dirname(TOOL), 'profiles', 'dicom_e11.profile'), encoding='utf-8').read() if prof == 'e11' else prof
        pfile = 'e11' if prof == 'e11' else put('p_%s.profile' % name, prof)
        out = os.path.join(WORK, '%s.%s%s' % (os.path.splitext(base)[0], name, ext))
        try: run('anonymize', '-p', pfile, f, '-o', out, '--comment', 'check_anonymize')
        except RuntimeError as e: bad(str(e)); continue
        dst = members(out)
        if sorted(dst) != sorted(src): bad('%s: members %s vs %s' % (name, sorted(dst), sorted(src))); continue
        for n in src:
            what = '%s i3d(%d)' % (name, n) if n else name
            I = read_member(src[n], f); J = read_member(dst[n], out)
            same_data(I, J, what)
            a, b = raw_infos(I), raw_infos(J)
            want = {k: v for k, v in a.items() if rule(ptext, k[5:]) != 'remove'}
            if set(b) != set(want): bad('%s: keys %s' % (what, sorted(set(b) ^ set(want))[:6]))
            for k in want:
                if k in b and b[k].split('#')[0].strip() != want[k].split('#')[0].strip(): bad('%s: value of %s' % (what, k))
            vk0, vk = visible_keys(src[n]), visible_keys(dst[n])
            if vk is not None:
                for k in b:
                    act = rule(ptext, k[5:])
                    where = 'V' if k in vk else 'H'
                    exp = {'visible': 'V', 'hidden': 'H'}.get(act, 'V' if k in vk0 else 'H')
                    if where != exp: bad('%s: %s is %s, expected %s' % (what, k, where, exp))
        # estable: otra vez, los mismos bytes
        again = out + '.again' + ext
        run('anonymize', '-p', pfile, out, '-o', again, '--comment', 'check_anonymize')
        if not filecmp.cmp(out, again, shallow=False): bad(name + ': a second pass changes the bytes')
        os.remove(again)
        run('verify', out)
    # ir y volver: todo oculto y luego todo a la vista = todo a la vista directamente
    h = os.path.join(WORK, '%s.allhidden%s' % (os.path.splitext(base)[0], ext))
    back = os.path.join(WORK, '%s.back%s' % (os.path.splitext(base)[0], ext))
    run('anonymize', '-p', os.path.join(WORK, 'p_allvisible.profile'), h, '-o', back)
    v = os.path.join(WORK, '%s.allvisible%s' % (os.path.splitext(base)[0], ext))
    for n, raw in members(back).items():
        if visible_keys(raw) != visible_keys(members(v)[n]): bad('round trip i3d(%d): visible keys differ' % n)

# --outdir con carpetas (2026-12-01, la auditoria FM104): cada fichero con su ruta dentro de la
# carpeta dada; dos que irian al mismo nombre, o un destino que ya existe, y no se escribe nada;
# con --overwrite, el que ya existe se sustituye (ronda 4)
def rc_of(*a):
    r = subprocess.run([TOOL] + list(a), capture_output=True, text=True, encoding='utf-8')
    return r.returncode, r.stdout + r.stderr
def files_in(d):
    return sorted(os.path.relpath(os.path.join(r, x), d) for r, _, xs in os.walk(d) for x in xs) if os.path.isdir(d) else []
I3 = [f for f in FILES if f.lower().endswith('.i3d')]
if len(I3) >= 2:
    print('--outdir (FM104)')
    W = os.path.join(WORK, 'fm104')
    shutil.rmtree(W, ignore_errors=True)
    for sub, f in (('a', I3[0]), ('b', I3[1])):
        os.makedirs(os.path.join(W, 'in', sub))
        shutil.copyfile(f, os.path.join(W, 'in', sub, 'x.i3d'))
    pr = put('p_fm104.profile', 'hidden *\n')
    out = os.path.join(W, 'out')
    rc, o = rc_of('anonymize', '-p', pr, os.path.join(W, 'in'), '--outdir', out)
    if rc != 0 or files_in(out) != [os.path.join('a', 'x.i3d'), os.path.join('b', 'x.i3d')]: bad('outdir: rc %d, %s: %s' % (rc, files_in(out), o))
    else:
        for sub, f in (('a', I3[0]), ('b', I3[1])):
            same_data(read_member(open(f, 'rb').read(), f), read_member(open(os.path.join(out, sub, 'x.i3d'), 'rb').read(), sub), 'outdir ' + sub)
    # otra vez a la misma carpeta: ya existen -> codigo 1, nada cambia
    before = {x: open(os.path.join(out, x), 'rb').read() for x in files_in(out)}
    rc, o = rc_of('anonymize', '-p', pr, os.path.join(W, 'in'), '--outdir', out)
    if rc != 1 or 'already exists' not in o or {x: open(os.path.join(out, x), 'rb').read() for x in files_in(out)} != before: bad('outdir again: rc %d: %s' % (rc, o))
    # --overwrite (2026-12-01, Ernesto, FM104 ronda 4): lo que ya existe se sustituye -> codigo 0 y
    # los bytes nuevos (out/a/x.i3d pasa a tener los de OTRO fichero; tras --overwrite, los de a)
    shutil.copyfile(I3[1], os.path.join(out, 'a', 'x.i3d'))
    rc, o = rc_of('anonymize', '-p', pr, os.path.join(W, 'in'), '--outdir', out, '--overwrite')
    if rc != 0 or files_in(out) != [os.path.join('a', 'x.i3d'), os.path.join('b', 'x.i3d')]: bad('--overwrite: rc %d, %s: %s' % (rc, files_in(out), o))
    else:
        now = {x: open(os.path.join(out, x), 'rb').read() for x in files_in(out)}
        if now != before: bad('--overwrite: the bytes are not those of a new anonymization')
        same_data(read_member(open(I3[0], 'rb').read(), I3[0]), read_member(now[os.path.join('a', 'x.i3d')], 'a'), '--overwrite a')
        if [x for r, _, xs in os.walk(out) for x in xs if x.endswith('.tmp') or '.part' in x]: bad('--overwrite left a temporary file')
    # dos ficheros sueltos con el mismo nombre -> codigo 1, nada escrito
    out2 = os.path.join(W, 'out2')
    rc, o = rc_of('anonymize', '-p', pr, os.path.join(W, 'in', 'a', 'x.i3d'), os.path.join(W, 'in', 'b', 'x.i3d'), '--outdir', out2)
    if rc != 1 or 'would both go to' not in o or files_in(out2): bad('same name: rc %d, %s: %s' % (rc, files_in(out2), o))
    rc, o = rc_of('anonymize', '-p', pr, os.path.join(W, 'in', 'a', 'x.i3d'), os.path.join(W, 'in', 'b', 'x.i3d'), '--outdir', out2, '--dry-run')
    if rc != 1 or files_in(out2): bad('same name, dry-run: rc %d: %s' % (rc, o))
    # con --overwrite, dos al mismo destino siguen siendo codigo 1 sin escribir nada (tambien si ya existe)
    rc, o = rc_of('anonymize', '-p', pr, os.path.join(W, 'in', 'a', 'x.i3d'), os.path.join(W, 'in', 'b', 'x.i3d'), '--outdir', out2, '--overwrite')
    if rc != 1 or 'would both go to' not in o or files_in(out2): bad('same name, --overwrite: rc %d, %s: %s' % (rc, files_in(out2), o))
    os.makedirs(out2);  shutil.copyfile(I3[1], os.path.join(out2, 'x.i3d'));  b0 = open(os.path.join(out2, 'x.i3d'), 'rb').read()
    rc, o = rc_of('anonymize', '-p', pr, os.path.join(W, 'in', 'a', 'x.i3d'), os.path.join(W, 'in', 'b', 'x.i3d'), '--outdir', out2, '--overwrite')
    if rc != 1 or open(os.path.join(out2, 'x.i3d'), 'rb').read() != b0 or files_in(out2) != ['x.i3d']: bad('same name, existing, --overwrite: rc %d: %s' % (rc, o))
    shutil.rmtree(out2, ignore_errors=True)
    # --overwrite sin --outdir: mal uso
    rc, o = rc_of('anonymize', '-p', pr, os.path.join(W, 'in', 'a', 'x.i3d'), '--dry-run', '--overwrite')
    if rc == 0 or rc == 1: bad('--overwrite without --outdir: rc %d: %s' % (rc, o))
    # --outdir la propia carpeta de entrada (con una barra al final): es el mismo fichero, se reescribe
    rc, o = rc_of('anonymize', '-p', pr, os.path.join(W, 'in') + os.sep, '--outdir', os.path.join(W, 'in'))
    if rc != 0 or files_in(os.path.join(W, 'in')) != [os.path.join('a', 'x.i3d'), os.path.join('b', 'x.i3d')]: bad('outdir = input: rc %d: %s' % (rc, o))
    # extract de un .mi3d de nombre largo: cada miembro su fichero (el recorte no se lleva el numero)
    lm = os.path.join(W, 'L' * 125 + '.mi3d')
    run('pack', lm, I3[0], I3[1], I3[0])
    ex = os.path.join(W, 'ex')
    run('extract', lm, '--outdir', ex)
    if len(files_in(ex)) != 3: bad('extract, long name: %s' % files_in(ex))
    # extract sobre lo que ya existe (2026-12-28, la auditoria ZC113): no escribe NADA, codigo 1;
    # con --overwrite, si; un miembro pedido dos veces, una
    first, second = [os.path.join(ex, f) for f in files_in(ex)[:2]]
    good = open(first, 'rb').read()
    open(first, 'wb').write(b'edited by hand');  os.remove(second)
    rc, o = rc_of('extract', lm, '--outdir', ex)
    if rc != 1 or 'already exists' not in o or open(first, 'rb').read() != b'edited by hand' or os.path.exists(second): bad('extract over an existing file: rc %d: %s %s' % (rc, o, files_in(ex)))
    rc, o = rc_of('extract', lm, '--outdir', ex, '--overwrite')
    if rc != 0 or open(first, 'rb').read() != good or len(files_in(ex)) != 3: bad('extract --overwrite: rc %d: %s %s' % (rc, o, files_in(ex)))
    rc, o = rc_of('extract', lm, '2', '2', '--outdir', os.path.join(W, 'ex2'))
    if rc != 0 or len(files_in(os.path.join(W, 'ex2'))) != 1: bad('extract 2 2: rc %d: %s' % (rc, o))
    shutil.rmtree(W, ignore_errors=True)

print('check_anonymize: %d files, %d failures' % (len(FILES), fails))
sys.exit(1 if fails else 0)
