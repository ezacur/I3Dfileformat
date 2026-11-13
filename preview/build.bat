@echo off
rem build.bat -- compila I3DShell.dll (las miniaturas y el panel de vista previa de .i3d y .mi3d en
rem el Explorador) y sus pruebas ThumbTest.exe y PreviewTest.exe, con MSVC 2022, en preview\build\.
rem
rem El nucleo del lector (cpp\i3d.cpp, y cpp\mi3d.cpp para las etiquetas de los miembros) va
rem DENTRO, compilado como en mi3d.dll (sin DCMTK: no se leen pixeles de un <dicom>). Usa los
rem objetos de zlib, CharLS y lodepng que deja cpp\build.bat en cpp\build\: compilalo antes.
setlocal
rem el MSVC 2022 de esta maquina: vswhere lo encuentra donde se haya instalado (como cpp\build.bat)
set VSW="%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set VSDIR=
for /f "usebackq delims=" %%i in (`%VSW% -version [17.0^,18.0^) -products * -property installationPath`) do set VSDIR=%%i
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvarsall.bat" ( echo build.bat: no MSVC 2022 with the C++ tools ^(vswhere^) & exit /b 1 )
call "%VSDIR%\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul || exit /b 1
cd /d "%~dp0"
if not exist build mkdir build
set B=..\cpp\build
if not exist %B%\lodepng.obj (
  echo build.bat: no %B%\lodepng.obj -- run cpp\build.bat first
  exit /b 1
)
set Z=..\third_party\zlib-1.3.2
set C=..\third_party\charls-2.4.5
set P=..\third_party\lodepng-20261006
set ZOBJ=%B%\adler32.obj %B%\compress.obj %B%\crc32.obj %B%\deflate.obj %B%\infback.obj %B%\inffast.obj %B%\inflate.obj %B%\inftrees.obj %B%\trees.obj %B%\uncompr.obj %B%\zutil.obj
set COBJ=%B%\charls_jpegls_decoder.obj %B%\charls_jpegls_encoder.obj %B%\jpeg_stream_reader.obj %B%\jpeg_stream_writer.obj %B%\jpegls.obj %B%\jpegls_error.obj %B%\validate_spiff_header.obj %B%\version.obj

rem la instalada (Install.cmd) es una copia en %LOCALAPPDATA%: esta se puede recompilar siempre
cl /nologo /std:c++17 /O2 /DNDEBUG /EHsc /W4 /fp:precise /MD /DI3D_HAVE_ZLIB /DI3D_HAVE_CHARLS /DCHARLS_STATIC /DI3D_HAVE_LODEPNG /I%Z% /I%C%\include /I%P% /LD I3DShell.cpp Preview.cpp ..\cpp\i3d.cpp ..\cpp\i3d_write.cpp ..\cpp\i3d_edit.cpp ..\cpp\mi3d.cpp %ZOBJ% %COBJ% %B%\lodepng.obj /Fobuild\ /Febuild\I3DShell.dll || exit /b 1
cl /nologo /std:c++17 /O2 /DNDEBUG /EHsc /W4 /MD test\ThumbTest.cpp /Fobuild\ /Febuild\ThumbTest.exe || exit /b 1
cl /nologo /std:c++17 /O2 /DNDEBUG /EHsc /W4 /MD test\PreviewTest.cpp /Fobuild\ /Febuild\PreviewTest.exe || exit /b 1
echo build.bat: ok
