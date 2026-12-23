param(
    [string]$ToolchainRoot = 'G:\hjs-tc',
    [string]$BuildDirectory,
    [ValidateRange(1, 64)]
    [int]$Jobs = 16,
    [switch]$Offline,
    [string]$YamlSource,
    [switch]$ConfigureOnly
)
$ErrorActionPreference = 'Stop'
if (!$BuildDirectory) { throw 'Specify a fresh -BuildDirectory. For existing migration caches use tools/build-isolated.ps1.' }
$build = [System.IO.Path]::GetFullPath($BuildDirectory)
if (Test-Path -LiteralPath $build) { throw 'Refusing to reconfigure an existing directory. Choose a new directory.' }
$ToolchainRoot = (Resolve-Path -LiteralPath $ToolchainRoot).ProviderPath
$cache = Join-Path $ToolchainRoot 'fetch'
$cachedJuce = Join-Path $cache 'juce-src'
if ($Offline) {
    if ($Jobs -ne 16) { throw 'Migration builds require 16 jobs.' }
    if (!$YamlSource) { $YamlSource = Join-Path $cache 'yaml_cpp-src' }
    $YamlSource = (Resolve-Path -LiteralPath $YamlSource).ProviderPath
    foreach ($inputFile in @((Join-Path $YamlSource 'CMakeLists.txt'),
            (Join-Path $cachedJuce 'CMakeLists.txt'),
            (Join-Path $cache 'onnxruntime-src\runtimes\win-x64\native\onnxruntime.dll'),
            (Join-Path $cache 'directml_runtime-src\bin\x64-win\DirectML.dll'))) {
        if (!(Test-Path -LiteralPath $inputFile -PathType Leaf)) { throw "Missing offline dependency: $inputFile" }
    }
    foreach ($root in @($PSScriptRoot,$cache,$YamlSource)) {
        if ($build.StartsWith($root.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)) { throw 'Build must be outside the source and dependency trees.' }
    }
    if (Get-ChildItem -LiteralPath $cachedJuce -Recurse -Force -Attributes ReparsePoint) { throw 'JUCE source contains redirected entries.' }
}
$previous = @{}
foreach ($key in 'HACHI_TC_ROOT','TEMP','TMP','PATH','CMAKE_BUILD_PARALLEL_LEVEL') {
    $previous[$key] = [Environment]::GetEnvironmentVariable($key,'Process')
}
try {
New-Item -ItemType Directory -Path $build -ErrorAction Stop | Out-Null
$env:HACHI_TC_ROOT = $ToolchainRoot
$env:TEMP = Join-Path $build 'tmp'
$env:TMP = $env:TEMP
$tools = Join-Path $ToolchainRoot 'packages\clang64\bin'
$env:PATH = "$tools;$env:PATH"
# JUCE bootstraps juceaide during configure; bound that nested build as well.
$env:CMAKE_BUILD_PARALLEL_LEVEL = "$Jobs"
New-Item -ItemType Directory -Force $env:TEMP | Out-Null
$cmake = Join-Path $tools 'cmake.exe'
$source = Join-Path $PSScriptRoot 'juce'
$toolchain = Join-Path $source 'cmake\windows-msys2-xwin-native.cmake'
$deps = Join-Path $build '_deps'
New-Item -ItemType Directory -Force $deps | Out-Null
$configureArgs = @('-S', $source, '-B', $build, '-G', 'Ninja',
    '-DCMAKE_BUILD_TYPE=Release', "-DCMAKE_TOOLCHAIN_FILE=$toolchain",
    "-DFETCHCONTENT_BASE_DIR=$deps", '-DHACHI_ENABLE_ONNX_ANALYSIS=ON')
if ($Offline) {
    $configureArgs += @('-DFETCHCONTENT_FULLY_DISCONNECTED=ON', '-DFETCHCONTENT_UPDATES_DISCONNECTED=ON',
        "-DFETCHCONTENT_SOURCE_DIR_YAML_CPP=$YamlSource")
}
# Shared dependency build/subbuild caches contain absolute paths from the old
# E: toolchain. Reuse downloaded sources only, with build state under this build.
foreach ($dependency in @('directml_runtime', 'onnxruntime')) {
    $cachedDependency = Join-Path $cache "$dependency-src"
    if (Test-Path $cachedDependency) {
        $configureArgs += "-DFETCHCONTENT_SOURCE_DIR_$($dependency.ToUpperInvariant())=$cachedDependency"
    }
}
# Project CMake patches JUCE in place. Keep the shared checkout untouched and
# repair its pre-existing juceaide toolchain path only in our private copy.
$privateJuce = Join-Path $deps 'juce-src'
if (Test-Path $cachedJuce) {
    if (-not (Test-Path (Join-Path $privateJuce 'CMakeLists.txt'))) {
        New-Item -ItemType Directory -Force $privateJuce | Out-Null
        Get-ChildItem -LiteralPath $cachedJuce -Force |
            Where-Object { $_.Name -ne '.git' } |
            Copy-Item -Destination $privateJuce -Recurse -Force
    }
    $juceaideFile = Join-Path $privateJuce 'extras\Build\juceaide\CMakeLists.txt'
    $juceaide = [System.IO.File]::ReadAllText($juceaideFile)
    $nativeToolchain = $toolchain.Replace('\', '/')
    $repaired = [regex]::Replace($juceaide,
        '"-DCMAKE_TOOLCHAIN_FILE=[^"\r\n]*"(?= # HachiShifter passes the native toolchain)',
        "`"-DCMAKE_TOOLCHAIN_FILE=$nativeToolchain`"")
    if ($repaired -ne $juceaide) {
        [System.IO.File]::WriteAllText($juceaideFile, $repaired)
    }
    $configureArgs += "-DFETCHCONTENT_SOURCE_DIR_JUCE=$privateJuce"
}
Write-Host "Configuring integrated source: $source"
Write-Host "Dedicated build directory: $build"
# Windows PowerShell 5.1 can turn redirected CMake warnings into terminating
# NativeCommandErrors. Use the executable's exit status, not its stderr stream.
try {
    $ErrorActionPreference = 'Continue'
    & $cmake @configureArgs
    $configureExit = $LASTEXITCODE
} finally { $ErrorActionPreference = 'Stop' }
if ($configureExit -ne 0) { throw "CMake configure failed ($configureExit)" }
if (-not $ConfigureOnly) {
    try {
        $ErrorActionPreference = 'Continue'
        & $cmake --build $build --target HachiShifterNext --parallel $Jobs
        $buildExit = $LASTEXITCODE
    } finally { $ErrorActionPreference = 'Stop' }
    if ($buildExit -ne 0) { throw "Build failed ($buildExit)" }
}
} finally {
    foreach ($key in $previous.Keys) { [Environment]::SetEnvironmentVariable($key,$previous[$key],'Process') }
}
