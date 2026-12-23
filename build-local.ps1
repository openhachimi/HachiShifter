# Local MSVC build of the integrated edition. Keep this script ASCII for PS 5.1.
param(
    [string]$Config = 'RelWithDebInfo',
    [string]$SourceLink = '',
    [string]$DependencyRoot = '',
    [ValidateRange(1,64)][int]$Jobs = 16,
    [switch]$Reconfigure
)
$ErrorActionPreference = 'Stop'
$Cmake = 'F:\VS\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
if (-not (Test-Path -LiteralPath $Cmake)) {
    $Cmake = (Get-Command cmake -ErrorAction Stop).Source
}
if (-not $SourceLink) { $SourceLink = $PSScriptRoot }
if ($SourceLink -match '[^\x00-\x7F]') {
    throw 'Pass -SourceLink with an ASCII junction pointing to THIS repository (see docs/local-integration-20260924.md).'
}
if (-not (Test-Path -LiteralPath (Join-Path $SourceLink 'juce\CMakeLists.txt'))) {
    throw "Source link is missing: $SourceLink"
}
# Equal CMake files do not prove two checkouts are the same worktree.
$thisGit = git -C $PSScriptRoot rev-parse --absolute-git-dir
if ($LASTEXITCODE -ne 0) { throw 'Expected a Git working tree' }
$linkedGit = git -C $SourceLink rev-parse --absolute-git-dir
if ($LASTEXITCODE -ne 0 -or $thisGit -ne $linkedGit) { throw 'SourceLink points to another source tree.' }
$Build = Join-Path $SourceLink 'build-integrated'
$Cache = Join-Path $Build 'CMakeCache.txt'
if (Test-Path -LiteralPath $Build) {
    if (!(Test-Path -LiteralPath $Cache) -or ((Get-Item -LiteralPath $Build).Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unexpected build directory' }
    $rows = [IO.File]::ReadAllLines($Cache)
    $homeRow = @($rows -match '^CMAKE_HOME_DIRECTORY:INTERNAL=')
    if ($homeRow.Count -ne 1 -or [IO.Path]::GetFullPath(($homeRow[0] -split '=',2)[1]) -ne [IO.Path]::GetFullPath((Join-Path $SourceLink 'juce')) -or
        $rows -notcontains 'CMAKE_GENERATOR:INTERNAL=Visual Studio 17 2022' -or $rows -notcontains 'HACHI_DISPLAY_VERSION:STRING=dev') { throw 'Foreign or stale MSVC cache' }
}
if ($Config -notin @('Debug','Release','RelWithDebInfo','MinSizeRel')) { throw 'Invalid build configuration' }
$exe = Join-Path $Build "HachiShifterNext_artefacts\$Config\HachiShifter Next.exe"
if (Get-Process -Name 'HachiShifter Next' -ErrorAction SilentlyContinue | Where-Object { !$_.Path -or $_.Path -eq $exe }) { throw 'Build output in use' }
if ($Reconfigure -or -not (Test-Path -LiteralPath $Cache)) {
    $ConfigureArgs = @('-S', (Join-Path $SourceLink 'juce'), '-B', $Build,
        '-G', 'Visual Studio 17 2022', '-A', 'x64', '-DHACHI_ENABLE_ONNX_ANALYSIS=ON')
    $PrivateJuce = Join-Path $SourceLink '.deps\juce-src'
    if (Test-Path -LiteralPath $PrivateJuce) {
        $ConfigureArgs += "-DFETCHCONTENT_SOURCE_DIR_JUCE=$PrivateJuce"
    }
    if ($DependencyRoot) {
        $ConfigureArgs += "-DFETCHCONTENT_SOURCE_DIR_ONNXRUNTIME=$DependencyRoot/onnxruntime-src"
        $ConfigureArgs += "-DFETCHCONTENT_SOURCE_DIR_DIRECTML_RUNTIME=$DependencyRoot/directml_runtime-src"
    }
    & $Cmake @ConfigureArgs
    if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
}
& $Cmake --build $Build --config $Config --target HachiShifterNext --parallel $Jobs
if ($LASTEXITCODE -ne 0) { throw 'CMake build failed.' }
Write-Host (Join-Path $Build "HachiShifterNext_artefacts\$Config\HachiShifter Next.exe")
