# Install.ps1 -- las miniaturas y el panel de vista previa de .i3d y .mi3d en el Explorador, PARA ESTE
# USUARIO (sin administrador). Copia build\I3DShell.dll a %LOCALAPPDATA%\I3DShell\I3DShell-<hash>.dll
# (un nombre por version: la anterior puede seguir cargada por el Explorador, y no hace falta
# cerrarlo) y la registra en HKCU (regsvr32). Borra las copias viejas que ya no esten en uso.
# Uninstall.ps1 lo quita.
$ErrorActionPreference = 'Stop'
$src = Join-Path $PSScriptRoot 'build\I3DShell.dll'
if (-not (Test-Path -LiteralPath $src)) { throw "no $src -- run build.bat first" }
$dir = Join-Path $env:LOCALAPPDATA 'I3DShell'
New-Item -ItemType Directory -Force $dir | Out-Null
$sha = [Security.Cryptography.SHA256]::Create()
$hash = -join ($sha.ComputeHash([IO.File]::ReadAllBytes($src))[0..5] | ForEach-Object { $_.ToString("x2") })
$dst = Join-Path $dir "I3DShell-$hash.dll"
if (-not (Test-Path -LiteralPath $dst)) { Copy-Item -LiteralPath $src -Destination $dst }
$p = Start-Process regsvr32.exe -ArgumentList '/s', "`"$dst`"" -Wait -PassThru
if ($p.ExitCode -ne 0) { throw "regsvr32 failed ($($p.ExitCode))" }
# las copias anteriores: fuera las que se puedan (las cargadas, en la proxima instalacion)
Get-ChildItem -LiteralPath $dir -Filter 'I3DShell*.dll' | Where-Object { $_.FullName -ne $dst } |
    ForEach-Object { try { Remove-Item -LiteralPath $_.FullName -ErrorAction Stop } catch {} }
Write-Host "Install: ok ($dst). Thumbnails: View > Large icons; preview: Alt+P."
