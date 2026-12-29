#!/bin/sh
# Unas series (las carpetas, como argumentos: sh run_all.sh SERIE1 SERIE2 ...), con el conjunto de
# codecs que importa. Las rutas del corpus no van en el repositorio (2026-12-28, ZD115).
# Un solo proceso a la vez: la maquina es compartida.
# el Python del entorno 'i3d' de Miniforge (tests/environment.yml), o I3D_PYTHON
PY="${I3D_PYTHON:-$USERPROFILE/miniforge3/envs/i3d/python.exe}"
SET="zlib9,zlib9+sh,zlib9+di+sh,zlib9+dk+sh,zstd19+sh,zstd22+sh,zstd22+dk+sh,xz9e+sh,xz9e+dk+sh,brotli11+sh,jpegls,jpeg2k-rev,png9"
for S in "$@" ; do
  "$PY" bench_codecs.py "$S" "$SET"
done
