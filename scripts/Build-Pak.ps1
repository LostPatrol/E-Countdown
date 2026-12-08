# Author, validate, and package the cooked E-Countdown Blueprints.
#Requires -Version 7.4
[CmdletBinding()]
param(
    [string]$EngineRoot = (Join-Path $env:ProgramFiles 'Epic Games/UE_4.27'),
    [string]$BuildRoot = (Join-Path $PSScriptRoot '../../agent/codex/E-Countdown/build'),
    [ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version = '1.0.0'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = Split-Path $PSScriptRoot -Parent
$source = Join-Path $root 'engine/FSD'
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)
$run = Join-Path $BuildRoot ('evidence-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
$project = Join-Path $BuildRoot 'FSD.uproject'
$engine = Join-Path $EngineRoot 'Engine'
$editor = Join-Path $engine 'Binaries/Win64/UE4Editor-Cmd.exe'
$unrealPak = Join-Path $engine 'Binaries/Win64/UnrealPak.exe'
$dist = Join-Path $root 'dist'
$assets = 'InitCave', 'InitSpacerig', 'WBP_Countdown'
$null = New-Item -ItemType Directory -Path $BuildRoot,$run,$dist -Force
Copy-Item -LiteralPath (Join-Path $source 'FSD.uproject'),(Join-Path $source 'Source') -Destination $BuildRoot -Recurse -Force
Write-Host "Build evidence: $run"

# Persist both editor and tool logs so a failed stage can be diagnosed.
function Invoke-BuildStage([string]$Tool, [string]$Stage, [string[]]$Arguments) {
    $log = Join-Path $run "$Stage.log"
    & $Tool @Arguments *> $log
    if ($LASTEXITCODE -ne 0) {
        Get-Content -LiteralPath $log -Tail 30 | Write-Host
        throw "$Stage failed. See $log"
    }
}

$common = @($project, '-unattended', '-nullrhi', '-nosplash', '-nosound', '-nocrashreports')
Invoke-BuildStage (Join-Path $engine 'Build/BatchFiles/Build.bat') 'build' @(
    'FSDEditor', 'Win64', 'Development', "-Project=$project", '-WaitMutex', '-NoHotReloadFromIDE')
Invoke-BuildStage $editor 'author' ($common + @('-run=CountdownAuthor', "-abslog=$run/author-editor.log"))
if (!(Select-String -LiteralPath "$run/author-editor.log" -SimpleMatch 'E_COUNTDOWN_GENERATED' -Quiet)) {
    throw "Blueprint fixture did not finish. See $run/author-editor.log"
}

$cooked = Join-Path $run 'Cooked'
Invoke-BuildStage $editor 'cook' ($common + @('-run=Cook', '-TargetPlatform=WindowsNoEditor', '-NoDefaultMaps',
    '-NoGameAlwaysCook', '-unversioned', "-CookDir=$BuildRoot/Content/ECountdown", "-OutputDir=$cooked", "-abslog=$run/cook-editor.log"))
$registry = Join-Path $run 'AssetRegistry.bin'
Invoke-BuildStage $editor 'registry' ($common + @('-run=CountdownAuthor', "-RegistryInput=$cooked/FSD/AssetRegistry.bin",
    "-RegistryOutput=$registry", "-abslog=$run/registry-editor.log"))

# Include the three authored assets and their registry. The stock widget fixture stays in the build folder.
$files = [ordered]@{ 'AssetRegistry.bin' = $registry }
foreach ($asset in $assets) {
    foreach ($extension in 'uasset','uexp') {
        $entry = "Content/ECountdown/$asset.$extension"
        $files[$entry] = Join-Path $cooked "FSD/$entry"
    }
}
$response = Join-Path $run 'pak-response.txt'
$files.GetEnumerator() | ForEach-Object {
    if (!(Test-Path -LiteralPath $_.Value -PathType Leaf)) { throw "Missing cooked output $($_.Value)" }
    '"{0}" "../../../FSD/{1}"' -f $_.Value, $_.Key
} | Set-Content -LiteralPath $response -Encoding utf8NoBOM

$pak = Join-Path $run 'E-Countdown_P.pak'
Invoke-BuildStage $unrealPak 'pack' @($pak, "-Create=$response", '-abslog=NUL')
Invoke-BuildStage $unrealPak 'verify' @($pak, '-Verify', '-abslog=NUL')
Invoke-BuildStage $unrealPak 'list' @($pak, '-List', '-abslog=NUL')
$listing = Get-Content -LiteralPath "$run/list.log" -Raw
$entries = @([regex]::Matches($listing, '"([^"\r\n]+)" offset: \d+, size: \d+ bytes') | ForEach-Object { $_.Groups[1].Value })
if ($listing -notmatch '(?m)\bMount point \.\./\.\./\.\./FSD/\r?$' -or
    (Compare-Object @($files.Keys) $entries -CaseSensitive) -or
    !(Select-String -LiteralPath "$run/verify.log" -SimpleMatch "healthy, $($files.Count) files checked." -Quiet)) {
    throw "The Pak does not match the expected mount and payload. See $run."
}

$notice = Join-Path $run 'LICENSES.txt'
Copy-Item -LiteralPath (Join-Path $root 'LICENSE') -Destination $notice
$zip = Join-Path $run "E-Countdown-v$Version.zip"
Compress-Archive -LiteralPath $pak,$notice -DestinationPath $zip
$archive = [IO.Compression.ZipFile]::OpenRead($zip)
try {
    if (Compare-Object @('E-Countdown_P.pak','LICENSES.txt') @($archive.Entries.FullName) -CaseSensitive) {
        throw 'Unexpected entries in the installable ZIP.'
    }
    $stream = $archive.GetEntry('E-Countdown_P.pak').Open()
    try {
        if ((Get-FileHash -InputStream $stream).Hash -cne (Get-FileHash -LiteralPath $pak).Hash) {
            throw 'The archived Pak hash differs from the verified file.'
        }
    } finally { $stream.Dispose() }
} finally { $archive.Dispose() }
Copy-Item -LiteralPath $pak,$zip -Destination $dist -Force
Get-FileHash -LiteralPath (Join-Path $dist (Split-Path $pak -Leaf)),(Join-Path $dist (Split-Path $zip -Leaf)) -Algorithm SHA256
