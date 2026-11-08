# Uninstall.ps1 -- quita las miniaturas y el panel de .i3d y .mi3d (lo que puso Install.ps1, solo lo
# suyo: el DllUnregisterServer de la DLL borra las claves que apuntan a sus CLSID) y sus copias.
$dir = Join-Path $env:LOCALAPPDATA 'I3DShell'
$key = 'HKCU:\Software\Classes\CLSID\{C0CDABD6-93CD-40FB-A7F0-F9D3C6EA96BA}\InprocServer32'
$dll = (Get-ItemProperty -LiteralPath $key -ErrorAction SilentlyContinue).'(default)'
if (-not $dll) { $dll = Get-ChildItem -LiteralPath $dir -Filter 'I3DShell*.dll' -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName }
if ($dll -and (Test-Path -LiteralPath $dll)) { Start-Process regsvr32.exe -ArgumentList '/u', '/s', "`"$dll`"" -Wait }
$left = 0
Get-ChildItem -LiteralPath $dir -Filter 'I3DShell*.dll' -ErrorAction SilentlyContinue |
    ForEach-Object { try { Remove-Item -LiteralPath $_.FullName -ErrorAction Stop } catch { $left++ } }
if ($left) { Write-Host "Uninstall: unregistered; $left DLL still loaded by Windows stays in $dir until it is freed" }
else { Remove-Item -LiteralPath $dir -ErrorAction SilentlyContinue; Write-Host 'Uninstall: ok' }
