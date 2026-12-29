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
#   - each piece OPENS what the writer writes today (2026-12-28, the audit ZE101: every dist\ tool was
#     of 27 November and refused, with badMagic, the I3D01 of 30 November): a synthetic .i3d and
#     .mi3d are written with matlab\i3d.dll and mi3d.dll in a temporary folder, and read with
#     dist\'s two DLL, i3dinfo, i3dtool, I3DShell.dll (with preview\build\ThumbTest.exe, without
#     registering it), and the three .NET exes (I3DAnonymizer --dry-run, MI3DEditor --script,
#     I3DExplorer --script: their windows show for a moment). convert_to_MI3D.exe is not run (it
#     needs a folder of DICOM and the MATLAB Runtime): only its dates and its manifest, above
# What cannot be checked here is said ("not checked: ..."); it is not a failure.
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

# ---- each piece opens a file written now (ZE101)
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('dist_check_' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $tmp | Out-Null
$note = New-Object System.Collections.Generic.List[string]
# un .exe de ventana (normal: arrancado minimizado, el guion no llegaba a correr), como mucho 60 s (si no acaba se para ESE proceso): su codigo, o -999
function RunGui($exe, [string]$arguments) {
  $p = Start-Process -FilePath $exe -ArgumentList $arguments -PassThru -RedirectStandardOutput (Join-Path $tmp 'gui.out') -RedirectStandardError (Join-Path $tmp 'gui.err')
  $null = $p.Handle                                        # sin esto, ExitCode sale vacio
  if (-not $p.WaitForExit(60000)) { $p.Kill(); return -999 }
  return $p.ExitCode
}
function Said($f) { $x = Join-Path $tmp $f; if (Test-Path -LiteralPath $x) { ([IO.File]::ReadAllText($x) -replace '\s+', ' ').Trim() } else { '' } }
try {
  $w = @(); foreach ($n in 'i3d.dll','mi3d.dll') { $w += (Join-Path $Root "matlab\$n"); $w += (Join-Path $dist $n) }
  if ($w | Where-Object { -not (Test-Path -LiteralPath $_) }) { $bad.Add("cannot check that dist\ opens a new file: missing " + (($w | Where-Object { -not (Test-Path -LiteralPath $_) }) -join ', ')) }
  else {
    $q = $w | ForEach-Object { '@"' + $_ + '"' }           # cada DLL, por su ruta: son cuatro distintas
    Add-Type -TypeDefinition @"
using System; using System.Runtime.InteropServices;
public static class DistCheck {
  const string WI = $($q[0]), DI = $($q[1]), WM = $($q[2]), DM = $($q[3]);
  [DllImport(WI, CallingConvention = CallingConvention.Cdecl)] static extern IntPtr i3d_new();
  [DllImport(WI, CallingConvention = CallingConvention.Cdecl)] static extern void i3d_free(IntPtr w);
  [DllImport(WI, CallingConvention = CallingConvention.Cdecl)] static extern int i3d_set_data(IntPtr w, ushort[] a, string type, int nd, long[] dims);
  [DllImport(WI, CallingConvention = CallingConvention.Cdecl)] static extern int i3d_write(IntPtr w, byte[] path);
  [DllImport(WM, CallingConvention = CallingConvention.Cdecl)] static extern int mi3d_write_files(byte[] path, int n, IntPtr[] files, IntPtr[] tags, long reserve, string comment, int lazykeep);
  [DllImport(DI, CallingConvention = CallingConvention.Cdecl)] static extern IntPtr i3d_open(byte[] path);
  [DllImport(DI, CallingConvention = CallingConvention.Cdecl)] static extern void i3d_close(IntPtr f);
  [DllImport(DM, CallingConvention = CallingConvention.Cdecl)] static extern IntPtr mi3d_open(byte[] path);
  [DllImport(DM, CallingConvention = CallingConvention.Cdecl)] static extern void mi3d_close(IntPtr f);
  static byte[] U(string s) { return System.Text.Encoding.UTF8.GetBytes(s + "\0"); }
  public static string Write(string f, string m) {
    IntPtr w = i3d_new(); ushort[] a = new ushort[16 * 16 * 2]; for (int q = 0; q < a.Length; q++) a[q] = (ushort)(3 * q);
    if (i3d_set_data(w, a, "uint16", 3, new long[] { 16, 16, 2 }) != 0 || i3d_write(w, U(f)) != 0) return "matlab\\i3d.dll does not write " + f;
    i3d_free(w);
    byte[] b = U(f); IntPtr p = Marshal.AllocHGlobal(b.Length); Marshal.Copy(b, 0, p, b.Length);
    int rc = mi3d_write_files(U(m), 2, new IntPtr[] { p, p }, null, 0, null, 0); Marshal.FreeHGlobal(p);
    return rc != 0 ? "matlab\\mi3d.dll does not write " + m : "";
  }
  public static bool OpensI(string f) { IntPtr h = i3d_open(U(f)); if (h == IntPtr.Zero) return false; i3d_close(h); return true; }
  public static bool OpensM(string f) { IntPtr h = mi3d_open(U(f)); if (h == IntPtr.Zero) return false; mi3d_close(h); return true; }
}
"@
    $f1 = Join-Path $tmp 'new.i3d'; $f2 = Join-Path $tmp 'new.mi3d'
    $e = [DistCheck]::Write($f1, $f2)
    if ($e) { $bad.Add($e) }
    else {
      if (-not [DistCheck]::OpensI($f1)) { $bad.Add("does not open a new .i3d: $dist\i3d.dll") }
      if (-not [DistCheck]::OpensM($f2)) { $bad.Add("does not open a new .mi3d: $dist\mi3d.dll") }
      $ErrorActionPreference = 'Continue'                  # lo que un .exe escriba en stderr no es una excepcion
      $x = Join-Path $dist 'i3dinfo.exe'
      if (Test-Path -LiteralPath $x) { $o = & $x $f1 2>&1 | Out-String; if ($LASTEXITCODE) { $bad.Add("does not open a new .i3d: $x ($($o.Trim()))") } }
      $x = Join-Path $dist 'i3dtool.exe'
      if (Test-Path -LiteralPath $x) { $o = & $x verify $f1 $f2 2>&1 | Out-String; if ($LASTEXITCODE) { $bad.Add("does not verify a new .i3d and .mi3d: $x ($($o.Trim()))") } }
      $x = Join-Path $dist 'I3DShell\I3DShell.dll'; $tt = Join-Path $Root 'preview\build\ThumbTest.exe'
      if (-not (Test-Path -LiteralPath $tt)) { $note.Add("not checked: whether $x opens a new file (no $tt)") }
      elseif (Test-Path -LiteralPath $x) {
        $o = & $tt $x '-' 64 $f1 $f2 2>&1 | Out-String
        if ($o -notmatch '2 files: 2 ok') { $bad.Add("no thumbnail of a new .i3d and .mi3d: $x ($($o.Trim()))") }
      }
      $ErrorActionPreference = 'Stop'
      $x = Join-Path $dist 'I3DAnonymizer.exe'
      if (Test-Path -LiteralPath $x) { $rc = RunGui $x "--profile e11 `"$f1`" `"$f2`" --dry-run"; if ($rc -ne 0) { $bad.Add("does not open a new .i3d and .mi3d: $x (exit $rc) $(Said 'gui.err')") } }
      $x = Join-Path $dist 'MI3DEditor.exe'
      if (Test-Path -LiteralPath $x) {
        $s = Join-Path $tmp 'editor.txt'; [IO.File]::WriteAllText($s, "select 1`r`n")
        $rc = RunGui $x "`"$f2`" --script `"$s`""
        if ((Said 'editor.txt.log') -notmatch '1:.* \| 2:') { $bad.Add("does not open a new .mi3d: $x (exit $rc) $(Said 'editor.txt.log')") }
      }
      $x = Join-Path $dist 'I3DExplorer.exe'
      if (Test-Path -LiteralPath $x) {
        $s = Join-Path $tmp 'explorer.txt'; $o = Join-Path $tmp 'explorer.out'; [IO.File]::WriteAllText($s, "open $f2`r`nwait`r`nselect 1`r`nstats $o`r`nquit`r`n")
        $rc = RunGui $x "--script `"$s`""
        if ((Said 'explorer.out') -notmatch 'stacks 2 ') { $bad.Add("does not open a new .mi3d: $x (exit $rc) $(Said 'explorer.out') $(Said 'gui.err')") }
      }
    }
  }
} finally { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue }
$note | ForEach-Object { "build_dist: $_" }

if ($bad.Count) { "build_dist: dist\ is NOT coherent with the sources:"; $bad | ForEach-Object { "  $_" }; exit 1 }
"build_dist: dist\ is coherent with the sources"
exit 0
