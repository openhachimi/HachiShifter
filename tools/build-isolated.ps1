# Windows PowerShell 5.1. Only consume an already configured offline Ninja tree.
param(
    [Parameter(Mandatory=$true)][string]$BuildDirectory,
    [Parameter(Mandatory=$true)][ValidatePattern('^Check[0-9]+$')][string]$Profile,
    [switch]$CheckOnly
)
$ErrorActionPreference = 'Stop'
$source = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\juce'))
$build = (Resolve-Path -LiteralPath $BuildDirectory).ProviderPath
$cache = Join-Path $build 'CMakeCache.txt'
$manifest = Join-Path $build ($Profile.ToLowerInvariant()+'.ninja')
$values = @{}
foreach ($line in [IO.File]::ReadLines($cache)) {
    if ($line -match '^([A-Za-z0-9_]+):\w+=(.*)$') { $values[$matches[1]]=$matches[2] }
}
if (!$values.CMAKE_HOME_DIRECTORY -or [IO.Path]::GetFullPath($values.CMAKE_HOME_DIRECTORY) -ne $source) { throw 'Wrong source tree' }
if ($values.CMAKE_GENERATOR -ne 'Ninja' -or $values.FETCHCONTENT_FULLY_DISCONNECTED -ne 'ON' -or
    $values.HACHI_DISPLAY_VERSION -cne 'dev' -or $values.CMAKE_BUILD_TYPE -ne 'Release') { throw 'Expected offline Ninja dev cache' }
$target = "HachiShifterNext_artefacts\$Profile"
$exe = Join-Path $build "$target\HachiShifter Next.exe"
foreach ($dir in @($build,(Join-Path $build 'HachiShifterNext_artefacts'),(Join-Path $build $target),$exe,$manifest)) {
    if ((Test-Path -LiteralPath $dir) -and ((Get-Item -LiteralPath $dir -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw "Redirected build path: $dir" }
}
$graph = [IO.File]::ReadAllText($manifest).Replace('/','\')
$alias = 'build HachiShifterNext: phony '+$target+'\HachiShifter$ Next.exe'
if ($graph -cnotmatch ('(?m)^'+[regex]::Escape($alias)+'\r?$') -or !$graph.Contains(('build '+$target+'\HachiShifter$ Next.exe: CXX_EXECUTABLE_LINKER')) -or
    $graph -match 'HachiShifterNext_artefacts\\Release\\') { throw 'Output is not isolated' }
$ninja = $values.CMAKE_MAKE_PROGRAM
if (!$ninja -or !(Test-Path -LiteralPath $ninja -PathType Leaf) -or [IO.Path]::GetFileName($ninja) -ne 'ninja.exe') { throw 'Missing cached Ninja' }
if (Get-Process -Name 'HachiShifter Next' -ErrorAction SilentlyContinue | Where-Object { !$_.Path -or $_.Path -eq $exe }) { throw 'Target in use or process path unavailable' }
Write-Host "Verified: $source -> $exe (Ninja -j16)"
if ($CheckOnly) { return }
$oldPath=$env:PATH; $oldJobs=$env:CMAKE_BUILD_PARALLEL_LEVEL
try {
    $env:PATH=(Split-Path -Parent $ninja)+';'+$oldPath
    $env:CMAKE_BUILD_PARALLEL_LEVEL='16'
    & $ninja -C $build -f $manifest -j16 HachiShifterNext
    if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'Isolated Ninja build failed' }
} finally {
    $env:PATH=$oldPath; $env:CMAKE_BUILD_PARALLEL_LEVEL=$oldJobs
}
