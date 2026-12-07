[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string] $EditorExecutable,
    [Parameter(Mandatory)]
    [string] $ProjectFile,
    [Parameter(Mandatory)]
    [string] $Manifest,
    [Parameter(Mandatory)]
    [ValidateRange(1, 16384)]
    [int] $Width,
    [Parameter(Mandatory)]
    [ValidateRange(1, 16384)]
    [int] $Height,
    [Parameter(Mandatory)]
    [ValidateRange(1, 7200)]
    [int] $TimeoutSeconds
)

$ErrorActionPreference = 'Stop'
$editorPath = (Resolve-Path -LiteralPath $EditorExecutable).Path
$projectPath = (Resolve-Path -LiteralPath $ProjectFile).Path
$manifestPath = (Resolve-Path -LiteralPath $Manifest).Path
$settings = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
$scriptPath = Join-Path $PSScriptRoot 'VerifyMassMonsterRoster.py'
$output = [System.IO.Path]::GetFullPath($settings.output)
[System.IO.Directory]::CreateDirectory($output) | Out-Null
$resultPath = Join-Path $output 'result.json'
if (Test-Path -LiteralPath $resultPath) {
    throw "Choose a new output directory for each run. A result already exists at $resultPath"
}

$arguments = @(
    ('"' + $projectPath + '"'),
    $settings.map,
    '-unattended', '-nop4', '-nosplash', '-RenderOffScreen', '-NoSound',
    '-NoZenAutoLaunch', '-DDC-ForceMemoryCache',
    '-skipcompile', '-NoLiveCoding', '-DisablePlugins=ModelContextProtocol',
    '-EnablePlugins=PythonScriptPlugin,EditorScriptingUtilities',
    "-ResX=$Width", "-ResY=$Height", '-windowed', '-ForceRes',
    "-ini:EditorPerProjectUserSettings:[/Script/UnrealEd.LevelEditorPlaySettings]:PlayNetMode=PIE_Standalone,[/Script/UnrealEd.LevelEditorPlaySettings]:PlayNumberOfClients=1,[/Script/UnrealEd.LevelEditorPlaySettings]:RunUnderOneProcess=True,[/Script/UnrealEd.LevelEditorPlaySettings]:NewWindowWidth=$Width,[/Script/UnrealEd.LevelEditorPlaySettings]:NewWindowHeight=$Height",
    ('-ExecutePythonScript="' + $scriptPath + '"'),
    ('-ASMassRosterManifest="' + $manifestPath + '"'),
    ('-AbsLog="' + (Join-Path $output 'editor.log') + '"'),
    ('-ShaderWorkingDir="' + (Join-Path $output 'Shaders') + '"')
)
$process = Start-Process -FilePath $editorPath -ArgumentList $arguments -WindowStyle Hidden -PassThru
Write-Output "Started Unreal editor process $($process.Id). Result path: $resultPath"
if (!$process.WaitForExit($TimeoutSeconds * 1000)) {
    Stop-Process -InputObject $process
    throw "Unreal editor timed out after $TimeoutSeconds seconds."
}
if (!(Test-Path -LiteralPath $resultPath)) {
    throw "Unreal editor exited with $($process.ExitCode) without a result. See editor.log in $output"
}
$result = Get-Content -LiteralPath $resultPath -Raw | ConvertFrom-Json
$result | ConvertTo-Json -Depth 12
if ($process.ExitCode -ne 0 -or !$result.passed) {
    exit 1
}
