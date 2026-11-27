# PSO cache helper (see README.md in this folder). ASCII only. Works from any clone: paths are taken from this file's location.
#   pso.ps1 -Step list
#   pso.ps1 -Step record -Game <packaged Windows folder> [-GameArgs "..."]
#        runs the packaged DEVELOPMENT game with -logPSO. Play, then quit the game normally. New recordings are copied to Saved\PSO\rec.
#   pso.ps1 -Step build [-Name Play] [-Engine "C:\Program Files\Epic Games\UE_5.8"]
#        recordings in Saved\PSO\rec + the stable shader keys of THIS PC's last cook
#        -> Build\Windows\PipelineCaches\<Name>_ApocalypseSurvival_PCD3D_SM6.spc  (commit that file; the next cook builds it into the package)
param([string]$Step = "list", [string]$Game = "", [string]$Name = "Play", [string]$Engine = "", [string]$GameArgs = "")
$proj = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$recDir = Join-Path $proj "Saved\PSO\rec"
$shkDir = Join-Path $proj "Saved\Cooked\Windows\ApocalypseSurvival\Metadata\PipelineCaches"
$outDir = Join-Path $proj "Build\Windows\PipelineCaches"
$fmt = "PCD3D_SM6"      # the DX12 shader format. The DX11 keys (PCD3D_SM5) must never be mixed in: the cook asserts on such a file.

function Get-Recordings { if (Test-Path $recDir) { return @(Get-ChildItem $recDir -Filter *.rec.upipelinecache | Sort-Object LastWriteTime) } return @() }
function Get-Keys { if (Test-Path $shkDir) { return @(Get-ChildItem $shkDir -Filter "*$fmt.shk") } return @() }

if ($Step -eq "list") {
    $r = Get-Recordings; $k = Get-Keys
    "project: $proj"
    "recordings in Saved\PSO\rec: $($r.Count)"; $r | ForEach-Object { "  {0,10:N0} bytes  {1}  {2}" -f $_.Length, $_.LastWriteTime, $_.Name }
    "stable key files of the last cook: $($k.Count)"; $k | ForEach-Object { "  {0,10:N0} bytes  {1}  {2}" -f $_.Length, $_.LastWriteTime, $_.Name }
    "cache lists in Build\Windows\PipelineCaches:"; Get-ChildItem $outDir -Filter *.spc -ErrorAction SilentlyContinue | ForEach-Object { "  {0,10:N0} bytes  {1}  {2}" -f $_.Length, $_.LastWriteTime, $_.Name }
    return
}

if ($Step -eq "record") {
    if (-not $Game) { "STOP: -Game <packaged Windows folder> is needed (the folder that holds ApocalypseSurvival.exe and the ApocalypseSurvival folder)"; return }
    $exe = Join-Path $Game "ApocalypseSurvival\Binaries\Win64\ApocalypseSurvival.exe"
    if (-not (Test-Path $exe)) { "STOP: $exe not found. Recording needs a DEVELOPMENT package (a Shipping package has another exe name and writes elsewhere)."; return }
    $src = Join-Path $Game "ApocalypseSurvival\Saved\CollectedPSOs"
    $t0 = Get-Date
    "starting the game with -logPSO. Play through as much as you can, then QUIT NORMALLY (menu or window close): the recording is written on exit."
    $a = @("-logPSO"); if ($GameArgs) { $a += $GameArgs }
    $p = Start-Process -FilePath $exe -ArgumentList $a -PassThru
    $p.WaitForExit()
    New-Item -ItemType Directory -Force $recDir | Out-Null
    $new = @(Get-ChildItem $src -Filter *.rec.upipelinecache -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
    if (-not $new.Count) { "NO recording was written (was the game killed instead of closed?)"; return }
    # a packaged folder is wiped when it is staged again, so the recording is copied out at once
    foreach ($f in $new) { Copy-Item $f.FullName $recDir -Force; "recording saved: Saved\PSO\rec\{0} ({1:N0} bytes)" -f $f.Name, $f.Length }
    "next: pso.ps1 -Step build -Name <YourName>   (on the PC that cooked this package, before cooking again with changed content)"
    return
}

if ($Step -eq "build") {
    if ($Name -notmatch "^[A-Za-z0-9]+$") { "STOP: -Name must be letters and digits only"; return }
    $r = Get-Recordings; $k = Get-Keys
    if (-not $r.Count) { "STOP: no recordings in Saved\PSO\rec"; return }
    if ($k.Count -lt 2) { "STOP: no stable key files in $shkDir. Package once on this PC first (DefaultEngine.ini has NeedsShaderStableKeys=true)."; return }
    $newestKey = ($k | Sort-Object LastWriteTime | Select-Object -Last 1).LastWriteTime
    $old = @($r | Where-Object { $_.LastWriteTime -lt $newestKey })
    if ($old.Count) { "note: $($old.Count) recording(s) are older than the last cook ($newestKey). They only match if the shaders did not change in between; shaders that changed are dropped." }
    if (-not $Engine) {
        $Engine = "C:\Program Files\Epic Games\UE_5.8"
        $dat = "C:\ProgramData\Epic\UnrealEngineLauncher\LauncherInstalled.dat"
        if (Test-Path $dat) { $e = (Get-Content $dat -Raw | ConvertFrom-Json).InstallationList | Where-Object { $_.AppName -eq "UE_5.8" } | Select-Object -First 1; if ($e) { $Engine = $e.InstallLocation } }
    }
    $cmd = Join-Path $Engine "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
    if (-not (Test-Path $cmd)) { "STOP: $cmd not found. Pass -Engine <UE 5.8 folder>."; return }
    New-Item -ItemType Directory -Force $outDir | Out-Null
    $spc = Join-Path $outDir "${Name}_ApocalypseSurvival_$fmt.spc"
    $tmp = Join-Path $proj "Saved\PSO\${Name}_new_ApocalypseSurvival_$fmt.spc"
    if (Test-Path $tmp) { Remove-Item $tmp -Force }
    $log = Join-Path $proj "Saved\Logs\pso_build_$Name.log"
    $a = @("`"$(Join-Path $proj 'ApocalypseSurvival.uproject')`"", "-run=ShaderPipelineCacheTools", "expand")
    foreach ($f in $r) { $a += "`"$($f.FullName)`"" }
    $a += "`"$shkDir\*$fmt.shk`""; $a += "`"$tmp`""
    $a += @("-unattended", "-nosplash", "-nullrhi", "-abslog=`"$log`"")
    "converting $($r.Count) recording(s)... (about a minute)"
    $p = Start-Process -FilePath $cmd -ArgumentList $a -PassThru -WindowStyle Hidden
    if (-not $p.WaitForExit(1800000)) { Stop-Process -Id $p.Id -Force; "STOP: the tool did not finish"; return }
    if (Test-Path $log) { Select-String -Path $log -Pattern "Loaded \d+ PSOs total|Generated \d+ stable PSOs" | ForEach-Object { "  " + ($_.Line -replace "^.*LogShaderPipelineCacheTools: (Display: )?", "") } }
    if (-not (Test-Path $tmp) -or (Get-Item $tmp).Length -lt 1000) { "STOP: no cache list was written. See $log"; return }
    Move-Item $tmp $spc -Force
    "written: Build\Windows\PipelineCaches\{0} ({1:N0} bytes). Commit it; every cook from now on builds it into the package." -f (Split-Path $spc -Leaf), (Get-Item $spc).Length
    return
}
"unknown step: use list, record or build"
