# Download the MIT FP32 weights before configuring the editor. No Python needed.
param([string]$Models = (Join-Path $PSScriptRoot '../models'), [switch]$CheckOnly)
$ErrorActionPreference='Stop'
$out=Join-Path $Models 'astraf0'
if(!$CheckOnly){New-Item -Type Directory -Force $out | Out-Null}
$expected=@{
    'LICENSE'='DD11EE9D7CCB6B06F013897D10F942EC276A08B430B4E610DEAAD1B2ED2135DC'
    'astraf0.onnx'='679CDB0A963515BFCE89A607D77DC8FF1BB0CBA4CE1BEFE736A86CB88D98D062'
}
$base='https://raw.githubusercontent.com/KakaruHayate/libastraf0/a37947ab5b85b21d58a174355dad352944125396/models'
foreach($name in 'LICENSE','astraf0.onnx') {
    $file=Join-Path $out $name
    if(!(Test-Path -LiteralPath $file)) {
        if($CheckOnly){throw "Missing AstraF0 input: $name"}
        $temp="$file.$([guid]::NewGuid()).tmp"
        try {
            Invoke-WebRequest "$base/$name" -OutFile $temp -UseBasicParsing
            if((Get-FileHash -LiteralPath $temp).Hash -ne $expected[$name]){throw "Unexpected AstraF0 download: $name"}
            [IO.File]::Copy((Resolve-Path -LiteralPath $temp).Path,$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($file),$false)
        } finally {
            if((Test-Path -LiteralPath $temp -PathType Leaf) -and (Resolve-Path -LiteralPath $temp).Path -eq $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($temp)){Remove-Item -LiteralPath $temp}
        }
    }
    if(!(Test-Path -LiteralPath $file -PathType Leaf) -or (Get-FileHash -LiteralPath $file).Hash -ne $expected[$name]){throw "Unexpected AstraF0 input: $name"}
}
Write-Output 'Verified AstraF0 FP32 model and MIT notice'
