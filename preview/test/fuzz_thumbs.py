r"""Fuzzing del handler de miniaturas: los casos de tests/check_invalid.py (validos e invalidos) y
mutaciones al azar de unos ficheros buenos (p.ej. los de tests/make_phantoms.py), escritos en una
carpeta; despues  build\ThumbTest.exe build\I3DShell.dll - 256 CARPETA  no debe caerse con ninguno.

   python preview/test/fuzz_thumbs.py CARPETA_SALIDA CARPETA_DE_FICHEROS_BUENOS SEMILLA"""
import sys, os, random, glob
out, ph = sys.argv[1], sys.argv[2]
TESTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tests')
src = open(os.path.join(TESTS, 'check_invalid.py'), encoding='utf-8').read()
src = src[:src.index("d = tempfile.mkdtemp")]
sys.path.insert(0, TESTS)
g = {'__name__': 'x', '__file__': os.path.join(TESTS, 'check_invalid.py')}; exec(compile(src, 'check_invalid', 'exec'), g)
for k, (name, content, want) in enumerate(g['CASES']):
    open(os.path.join(out, 'case%02d.i3d' % k), 'wb').write(content)
rnd = random.Random(int(sys.argv[3]))
for f in sorted(glob.glob(os.path.join(ph, '*.*i3d'))):
    b = open(f, 'rb').read()
    end = b.find(b'\n---\n') + 5 if b.find(b'\n---\n') > 0 else 4096     # un I3Db: sin terminador a la vista
    for m in range(60):
        x = bytearray(b)
        for _ in range(rnd.choice([1, 2, 5, 20])):
            # en la cabecera la mitad de las veces; si no, en cualquier sitio
            p = rnd.randrange(end) if rnd.random() < 0.5 else rnd.randrange(len(x))
            x[p] = rnd.choice([rnd.randrange(256), ord('9'), ord('-'), ord(' '), 0xFF])
        if rnd.random() < 0.2: x = x[:rnd.randrange(len(x))]          # cortado
        ext = os.path.splitext(f)[1]
        open(os.path.join(out, f'mut_{os.path.basename(f).replace(' ', '_')}_{m:02d}{ext}'), 'wb').write(bytes(x))
print(len(os.listdir(out)), 'files')
