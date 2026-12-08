@echo off
rem build_dist.bat -- compila todas las utilidades y las deja juntas en dist\:
rem
rem   dist\convert_to_MI3D.exe      DICOM -> .mi3d (MATLAB Compiler; necesita el MATLAB Runtime R2022a)
rem   dist\i3dtool.exe              pack, append, remove, compact, extract, dump, verify, rewrite,
rem                                 audit, anonymize, profile
rem   dist\i3dinfo.exe              resumen de un .i3d
rem   dist\I3DExplorer.exe          visor de .i3d / .mi3d                  (.NET 8 Desktop Runtime)
rem   dist\I3DAnonymizer.exe        ver y anonimizar los info.*            (.NET 8 Desktop Runtime)
rem   dist\i3d.dll, mi3d.dll        las que usan i3dinfo y los dos .exe de .NET
rem   dist\profiles\                los perfiles de anonimizacion (dicom_e11.profile)
rem   dist\I3DShell\                miniaturas y vista previa en el Explorador de Windows:
rem                                 Install.cmd / Uninstall.cmd (este usuario, sin administrador)
rem   dist\UTILIDADES.html          el manual de todas ellas
rem
rem   dist\convert_to_MI3D.manifest.txt   lo que el .exe lleva de mTools: hash, bytes, fecha, ruta
rem
rem   build_dist                    todo menos convert_to_MI3D.exe (se deja el que haya en dist\)
rem   build_dist matlab             tambien convert_to_MI3D.exe, con build_convert en MATLAB: el
rem                                 matlab del PATH o el de I3D_MATLAB (y DICOMstack en su path),
rem                                 con un prefdir vacio (MATLAB_PREFDIR). Si lo que mete de mTools
rem                                 incluye copias de trabajo (libraries\scratch\), build_convert
rem                                 se NIEGA (build_convert:scratch) salvo con:
rem   build_dist matlab scratch     lo mismo, aceptando las copias de scratch\ (quedan en el
rem                                 manifiesto, y -version del .exe las lista)
rem   build_dist check              solo la comprobacion de abajo, sin compilar nada
rem
rem AL FINAL, SIEMPRE, build_dist_check.ps1 (2026-11-27, la auditoria MI12): dist\ igual a sus
rem fuentes (hash de cada fichero copiado; cpp\build, preview\build y los .exe de .NET no mas
rem viejos que sus fuentes; convert_to_MI3D.exe no mas viejo que matlab\, y los ficheros de su
rem manifiesto sin cambios). Si no, "NOT coherent", la lista, y codigo 1: antes acababa en "ok"
rem y 0 aunque avisara.
rem
rem El dotnet: el del PATH con el SDK 8, o el de la variable DOTNET (p.ej.
rem set DOTNET=%LOCALAPPDATA%\dotnet-sdk8\dotnet.exe).
setlocal
cd /d "%~dp0"
set DIST=%~dp0dist
if /i "%1"=="check" goto check
if "%DOTNET%"=="" set DOTNET=dotnet
if exist "%LOCALAPPDATA%\dotnet-sdk8\dotnet.exe" if "%DOTNET%"=="dotnet" set DOTNET=%LOCALAPPDATA%\dotnet-sdk8\dotnet.exe

echo ==== C++: i3d.dll, mi3d.dll, i3dinfo.exe, i3dtool.exe
call cpp\build.bat || ( echo build_dist: cpp\build.bat failed & exit /b 1 )
cd /d "%~dp0"
echo ==== I3DShell.dll
call preview\build.bat || ( echo build_dist: preview\build.bat failed & exit /b 1 )
cd /d "%~dp0"

if not exist "%DIST%" mkdir "%DIST%"
if not exist "%DIST%\profiles" mkdir "%DIST%\profiles"
if not exist "%DIST%\I3DShell" mkdir "%DIST%\I3DShell"

echo ==== .NET: I3DExplorer.exe, I3DAnonymizer.exe, MI3DEditor.exe (un .exe cada uno; las DLL nativas, al lado)
for %%p in (I3DExplorer I3DAnonymizer MI3DEditor) do (
  "%DOTNET%" publish csharp\%%p -c Release -r win-x64 --self-contained false -p:PublishSingleFile=true -p:DebugType=none -o "%DIST%" --nologo -v q || ( echo build_dist: dotnet publish %%p failed & exit /b 1 )
)

echo ==== copiar
copy /y cpp\build\i3dtool.exe "%DIST%\" >nul || exit /b 1
copy /y cpp\build\i3dinfo.exe "%DIST%\" >nul || exit /b 1
copy /y cpp\build\i3d.dll "%DIST%\" >nul || exit /b 1
copy /y cpp\build\mi3d.dll "%DIST%\" >nul || exit /b 1
copy /y profiles\*.profile "%DIST%\profiles\" >nul || exit /b 1
copy /y preview\build\I3DShell.dll "%DIST%\I3DShell\" >nul || exit /b 1
for %%f in (Install.cmd Install.ps1 Uninstall.cmd Uninstall.ps1) do copy /y preview\%%f "%DIST%\I3DShell\" >nul || exit /b 1
copy /y docs\UTILIDADES.html "%DIST%\" >nul || exit /b 1
rem lo que dejaba dotnet publish de otras versiones y no hace falta
for %%f in (I3D.Net.dll I3D.Net.pdb) do if exist "%DIST%\%%f" del "%DIST%\%%f"

if /i not "%1"=="matlab" goto nomatlab
echo ==== convert_to_MI3D.exe (MATLAB)
if "%I3D_MATLAB%"=="" set I3D_MATLAB=matlab
rem un prefdir LIMPIO: mcc mete el prefdir entero en el .exe (matlab.prf, con los ficheros
rem recientes del editor...), y build_convert se niega a compilar sin MATLAB_PREFDIR
set MATLAB_PREFDIR=%TEMP%\i3d_build_prefs_%RANDOM%%RANDOM%
if exist "%MATLAB_PREFDIR%" rmdir /s /q "%MATLAB_PREFDIR%"
mkdir "%MATLAB_PREFDIR%"
rem LA CARPETA, POR UNA VARIABLE DE ENTORNO Y NO DENTRO DEL -batch (2026-11-27, la auditoria
rem MI24): una ruta con apostrofo ('C:\it's repo') rompia la cadena de MATLAB ("Invalid
rem expression"). getenv la devuelve tal cual, sin comillas que escapar
set I3D_SRC=%~dp0matlab
set I3D_ARGS=
if /i "%2"=="scratch" set I3D_ARGS='','','Scratch',true
"%I3D_MATLAB%" -singleCompThread -batch "cd(getenv('I3D_SRC')); build_convert(%I3D_ARGS%)"
set RC=%ERRORLEVEL%
rmdir /s /q "%MATLAB_PREFDIR%"
set MATLAB_PREFDIR=
if not "%RC%"=="0" ( echo build_dist: build_convert failed & exit /b 1 )
:nomatlab
:check
rem dist\ contra sus fuentes (build_dist_check.ps1): codigo 1 si algo no casa (MI12). La
rem comprobacion de un convert_to_MI3D.exe viejo (la auditoria M3) esta ahora ahi dentro
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build_dist_check.ps1"
if errorlevel 1 exit /b 1
dir /b "%DIST%"
