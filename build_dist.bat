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
rem   build_dist                    todo menos convert_to_MI3D.exe (se deja el que haya en dist\)
rem   build_dist matlab             tambien convert_to_MI3D.exe, con build_convert en MATLAB: el
rem                                 matlab del PATH o el de I3D_MATLAB (y DICOMstack en su path)
rem
rem El dotnet: el del PATH con el SDK 8, o el de la variable DOTNET (p.ej.
rem set DOTNET=%LOCALAPPDATA%\dotnet-sdk8\dotnet.exe).
setlocal
cd /d "%~dp0"
set DIST=%~dp0dist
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

echo ==== .NET: I3DExplorer.exe, I3DAnonymizer.exe (un .exe cada uno; las DLL nativas, al lado)
for %%p in (I3DExplorer I3DAnonymizer) do (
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
"%I3D_MATLAB%" -batch "cd('%~dp0matlab'); build_convert" || ( echo build_dist: build_convert failed & exit /b 1 )
:nomatlab
if not exist "%DIST%\convert_to_MI3D.exe" echo build_dist: warning: no dist\convert_to_MI3D.exe -- run "build_dist matlab"

echo build_dist: ok
dir /b "%DIST%"
