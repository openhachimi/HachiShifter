# Build the optional Windows x64 plug-in with separately supplied FlatPitch 1.1 models.
param([Parameter(Mandatory=$true)][string]$Models,
      [Parameter(Mandatory=$true)][string]$Destination,
      [string]$Compiler)
$ErrorActionPreference='Stop'
if (!$Compiler -and $env:VSINSTALLDIR) {
    $candidate = Join-Path $env:VSINSTALLDIR 'MSBuild\Current\Bin\Roslyn\csc.exe'
    if (Test-Path -LiteralPath $candidate -PathType Leaf) { $Compiler = $candidate }
}
if (!$Compiler) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere -PathType Leaf) {
        $Compiler = & $vswhere -products '*' -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\Roslyn\csc.exe' |
            Select-Object -First 1
    }
}
if (!$Compiler) { $Compiler = (Get-Command csc.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1).Source }
if (!$Compiler) { throw 'Cannot find Roslyn. Use a Visual Studio Developer PowerShell or pass -Compiler with the path to csc.exe.' }
$source=$PSScriptRoot
$Models=(Resolve-Path -LiteralPath $Models).Path
$dst=[IO.Path]::GetFullPath($Destination)
if((Split-Path $dst -Leaf) -ne 'flatpitch'){throw 'Use an isolated plugins/flatpitch output folder.'}
if(Test-Path -LiteralPath (Join-Path $dst '../../HachiShifter Next.exe')){
    $runtime=(Resolve-Path -LiteralPath (Join-Path $dst '../../HachiShifter Next.exe')).Path
    if($runtime -notmatch 'HachiShifterNext_artefacts\\Check[0-9]+\\'){throw 'Build in staging, not in the installed editor.'}
}
New-Item -Type Directory -Force -Path "$dst/models" | Out-Null
$manifest=Get-Content -LiteralPath "$source/flatpitch.json" -Encoding utf8 -Raw | ConvertFrom-Json
foreach($v in $manifest.voices){
    if($v.code -notmatch '^F(0[1-9]|10)$'){throw 'Bad voice ID'}
    $file='FlatPitch_'+$v.code+'.dll'
    $dll=Join-Path $Models $file
    if((Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash -ne $v.sha256){throw "Unverified file $file"}
    if(!(Test-Path -LiteralPath "$dst/models/$file") -or ((Get-FileHash -LiteralPath "$dst/models/$file").Hash -ne $v.sha256)){Copy-Item -LiteralPath $dll -Destination "$dst/models/$file"}
}
foreach($name in 'LICENSE-RynthVX.txt','Rust-LICENSE-APACHE.txt','Rust-LICENSE-MIT.txt','WEIGHTS.md'){
    Copy-Item -LiteralPath "$Models/$name" -Destination "$dst/$name"
}
Copy-Item -LiteralPath "$source/flatpitch.json" -Destination "$dst/flatpitch.json"
if(Test-Path -LiteralPath "$source/README.md"){Copy-Item -LiteralPath "$source/README.md" -Destination "$dst/README.md"}
$opts=@('/nologo','/langversion:latest','/optimize+','/codepage:65001','/platform:x64','/utf8output','/deterministic','/r:System.dll','/r:System.Core.dll','/r:System.Drawing.dll','/r:System.Windows.Forms.dll','/r:System.Web.Extensions.dll',
        "/resource:$source/build-assets/jiedao.png,FlatPitch.Hachi.Jiedao.png")
$iconBuilder=Join-Path (Split-Path $dst -Parent) 'FlatPitch.IconTool.exe'
& $Compiler @opts /target:exe /main:FlatPitch.Hachi.BuildIcon "/out:$iconBuilder" "$source/Engine.cs" "$source/Look.cs" "$source/build-assets/Icon.cs"
if($LASTEXITCODE -ne 0){throw 'Icon build failed'}
& $iconBuilder $dst
if($LASTEXITCODE -ne 0){throw 'Icon rendering failed'}
& $Compiler @opts /target:winexe "/win32manifest:$source/app.manifest" "/win32icon:$dst/flatpitch.ico" "/out:$dst/FlatPitch.Hachi.exe" "$source/*.cs"
if($LASTEXITCODE -ne 0){throw 'Plugin build failed'}
Get-FileHash -LiteralPath "$dst/FlatPitch.Hachi.exe" -Algorithm SHA256 | Select-Object -ExpandProperty Hash
