# build_dist_check.ps1 -- is dist\ coherent with the sources? (build_dist.bat runs it at the end;
# "build_dist check" runs only this). Exit code 0 coherent, 1 not, with one line per problem.
#
# 2026-11-27, the audit MI12: dist\ had i3d.dll, mi3d.dll, i3dtool.exe and i3dinfo.exe of
# 13 November while cpp\ and cpp\build were of the 15th, no MI3DEditor.exe, and the
# convert_to_MI3D.exe of the 27th carried the DLL of the 15th; build_dist said "ok" and exit 0
# with a warning. What is checked:
#   - every file that build_dist copies is IDENTICAL (SHA-256) to its source (cpp\build,
#     preview\build, profiles, preview\*.cmd/ps1, docs\UTILIDADES.html), and present
#   - cpp\build is not older than cpp\ (*.cpp *.hpp *.h build.bat), preview\build\I3DShell.dll
#     not older than preview\ and cpp\, and matlab\i3d.dll / mi3d.dll are cpp\build's
#   - each .NET exe (I3DExplorer, I3DAnonymizer, MI3DEditor) is present and not older than
#     its project and csharp\I3D (*.cs *.csproj; without bin\ obj\)
#   - convert_to_MI3D.exe is present and not older than matlab\ (*.m but build*, *.dll); and,
#     with its manifest (convert_to_MI3D.manifest.txt, from build_convert), every mTools file
#     listed there still has the hash it was compiled with (MI7: the exe carries copies of
#     libraries\, scratch\DICOM among them)
param([string]$Root = $PSScriptRoot)
$ErrorActionPreference = 'Stop'
$dist = Join-Path $Root 'dist'
$bad = New-Object System.Collections.Generic.List[string]
function Get-Sha($f) { (Get-FileHash -Algorithm SHA256 -LiteralPath $f).Hash }
function Newest($dir, [string[]]$ext) {
  if (-not (Test-Path -LiteralPath $dir)) { return $null }
  Get-ChildItem -LiteralPath $dir -File -Recurse | Where-Object { ($ext -contains $_.Extension.ToLower() -or $ext -contains $_.Name.ToLower()) -and $_.FullName -notmatch '\\(bin|obj|build|test)\\' } |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
}
function Same($d, $s) {
  if (-not (Test-Path -LiteralPath $s)) { $bad.Add("not built: $s"); return }
  if (-not (Test-Path -LiteralPath $d)) { $bad.Add("missing: $d"); return }
  if ((Get-Sha $d) -ne (Get-Sha $s)) { $bad.Add("differs from its source: $d (source $s)") }
}
function NotOlder($f, $src, $what) {
  if (-not $src -or -not (Test-Path -LiteralPath $f)) { return }
  $t = (Get-Item -LiteralPath $f).LastWriteTime
  if ($t -lt $src.LastWriteTime) { $bad.Add("older than its sources: $f ($($t.ToString('yyyy-MM-dd HH:mm'))) < $($src.FullName) ($($src.LastWriteTime.ToString('yyyy-MM-dd HH:mm'))) [$what]") }
}

$cb = Join-Path $Root 'cpp\build'
foreach ($n in 'i3dtool.exe','i3dinfo.exe','i3d.dll','mi3d.dll') { Same (Join-Path $dist $n) (Join-Path $cb $n) }
$cppSrc = Newest (Join-Path $Root 'cpp') @('.cpp','.hpp','.h','build.bat')
foreach ($n in 'i3dtool.exe','i3dinfo.exe','i3d.dll','mi3d.dll') { NotOlder (Join-Path $cb $n) $cppSrc 'cpp\build.bat' }
foreach ($n in 'i3d.dll','mi3d.dll') { Same (Join-Path $Root "matlab\$n") (Join-Path $cb $n) }
Same (Join-Path $dist 'I3DShell\I3DShell.dll') (Join-Path $Root 'preview\build\I3DShell.dll')
$pvSrc = @( (Newest (Join-Path $Root 'preview') @('.cpp','.h','build.bat')), $cppSrc ) | Where-Object { $_ } | Sort-Object LastWriteTime -Descending | Select-Object -First 1
NotOlder (Join-Path $Root 'preview\build\I3DShell.dll') $pvSrc 'preview\build.bat'
foreach ($n in 'Install.cmd','Install.ps1','Uninstall.cmd','Uninstall.ps1') { Same (Join-Path $dist "I3DShell\$n") (Join-Path $Root "preview\$n") }
foreach ($p in Get-ChildItem -LiteralPath (Join-Path $Root 'profiles') -Filter *.profile) { Same (Join-Path $dist "profiles\$($p.Name)") $p.FullName }
Same (Join-Path $dist 'UTILIDADES.html') (Join-Path $Root 'docs\UTILIDADES.html')

$lib = Newest (Join-Path $Root 'csharp\I3D') @('.cs','.csproj')
foreach ($p in 'I3DExplorer','I3DAnonymizer','MI3DEditor') {
  $e = Join-Path $dist "$p.exe"
  if (-not (Test-Path -LiteralPath $e)) { $bad.Add("missing: $e"); continue }
  $src = @( (Newest (Join-Path $Root "csharp\$p") @('.cs','.csproj')), $lib ) | Where-Object { $_ } | Sort-Object LastWriteTime -Descending | Select-Object -First 1
  NotOlder $e $src "dotnet publish csharp\$p"
}

$exe = Join-Path $dist 'convert_to_MI3D.exe'
if (-not (Test-Path -LiteralPath $exe)) { $bad.Add("missing: $exe (build_dist matlab)") }
else {
  $m = Get-ChildItem -LiteralPath (Join-Path $Root 'matlab') -File | Where-Object { ($_.Extension -in '.m','.dll') -and $_.Name -notlike 'build*' } | Sort-Object LastWriteTime -Descending | Select-Object -First 1
  NotOlder $exe $m 'build_dist matlab'
  $man = Join-Path $dist 'convert_to_MI3D.manifest.txt'
  if (-not (Test-Path -LiteralPath $man)) { $bad.Add("no manifest: $man (an exe built before build_convert wrote one: what it carries of mTools is not known)") }
  else {
    $changed = 0; $first = ''
    foreach ($l in Get-Content -LiteralPath $man -Encoding UTF8) {
      if ($l -notmatch '^([0-9A-Fa-f]{64})\s+\d+\s+\S+ \S+\s+(.+)$') { continue }
      $f = $Matches[2]
      if (-not (Test-Path -LiteralPath $f) -or (Get-Sha $f) -ne $Matches[1].ToUpper()) { $changed++; if (-not $first) { $first = $f } }
    }
    if ($changed) { $bad.Add("convert_to_MI3D.exe was built from $changed file(s) that have changed since (e.g. $first): build_dist matlab") }
  }
}

if ($bad.Count) { "build_dist: dist\ is NOT coherent with the sources:"; $bad | ForEach-Object { "  $_" }; exit 1 }
"build_dist: dist\ is coherent with the sources"
exit 0
