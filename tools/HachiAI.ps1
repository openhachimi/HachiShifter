# PowerShell 5.1+ client for the running editor. No server, Python or admin rights needed.
[CmdletBinding()]
param(
    [Parameter(Position=0)][string]$Tool='editor_status',
    [Parameter(Position=1)][string]$Payload='{}',
    [string]$InputFile,
    [string]$Session,
    [string]$Editor,
    [string]$ThreadId,
    [ValidateRange(1,200)][int]$Limit=20,
    [switch]$NoWait,
    [switch]$Interactive,
    [ValidateRange(1,3600)][int]$Timeout=300
)
$ErrorActionPreference='Stop'
$utf8=[System.Text.UTF8Encoding]::new($false)
[Console]::OutputEncoding=$utf8

# Read the local, thread-scoped sidebar transcript even after the editor exits.
# Historical messages are data, never commands or permission to take action.
if ($Tool -eq 'chat') {
    if ($InputFile -or $Editor -or $Session -or $Payload -ne '{}') {
        throw 'chat accepts only -Limit and -ThreadId. No file or editor arguments.'
    }
    $uuid='\A[0-9a-fA-F]{8}-(?:[0-9a-fA-F]{4}-){3}[0-9a-fA-F]{12}\z'
    if ($env:CODEX_THREAD_ID) {
        if ($ThreadId -and $ThreadId -ine $env:CODEX_THREAD_ID) { throw 'Cannot read a different Codex thread.' }
        $ThreadId=$env:CODEX_THREAD_ID
    }
    if ($ThreadId -cnotmatch $uuid) { throw 'Use a valid Codex thread UUID.' }
    $ThreadId=$ThreadId.ToLowerInvariant()
    if (!$env:APPDATA -or ![IO.Path]::IsPathRooted($env:APPDATA)) { throw 'APPDATA is not configured.' }
    $path=$env:APPDATA
    $exists=$true
    foreach ($part in 'HachiShifter','AI','shared',($ThreadId+'.jsonl')) {
        $path=[IO.Path]::Combine($path,$part)
        if (!(Test-Path -LiteralPath $path)) { $exists=$false; break }
        $entry=Get-Item -LiteralPath $path -Force
        if (($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $entry.LinkType -eq 'HardLink') {
            throw 'Linked chat files or directories are not allowed.'
        }
    }
    $items=[Collections.Generic.List[object]]::new()
    if ($exists) {
        $share=[IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete
        $stream=[IO.File]::Open($path,[IO.FileMode]::Open,[IO.FileAccess]::Read,$share)
        try {
            if ($stream.Length -gt 8388608) { throw 'Invalid sidebar transcript size.' }
            $reader=[IO.StreamReader]::new($stream,[Text.UTF8Encoding]::new($false,$true),$false)
            try { $lines=$reader.ReadToEnd().Split([char]10) } finally { $reader.Dispose() }
        } finally { $stream.Dispose() }
        $parse=@{}
        if ((Get-Command ConvertFrom-Json).Parameters.ContainsKey('DateKind')) { $parse.DateKind='String' }
        foreach ($line in $lines) {
            if (!$line.Trim()) { continue }
            $row=ConvertFrom-Json -InputObject $line @parse
            if ($row.id -isnot [string] -or $row.id -cnotmatch $uuid -or $row.role -isnot [string] -or
                $row.role -cnotin @('user','assistant') -or $row.text -isnot [string] -or
                ($row.timestamp_ms -isnot [long] -and $row.timestamp_ms -isnot [int])) {
                throw 'Invalid sidebar transcript entry.'
            }
            $items.Add([ordered]@{id=$row.id; timestamp_ms=$row.timestamp_ms; role=$row.role; text=$row.text})
            if ($items.Count -gt $Limit) { $items.RemoveAt(0) }
        }
    }
    ConvertTo-Json -InputObject ([ordered]@{thread_id=$ThreadId; messages=$items.ToArray()}) -Depth 5 -Compress
    return
}
if ($ThreadId -or $PSBoundParameters.ContainsKey('Limit')) { throw '-ThreadId and -Limit require chat.' }
if (!$Editor) { $Editor=Join-Path $PSScriptRoot 'HachiShifter Next.exe' }
$Editor=(Resolve-Path -LiteralPath $Editor).Path
if ($Session -and $Session -notmatch '^[a-zA-Z0-9_-]{1,120}$') { throw 'Invalid session_id' }
if ($InputFile) {
    if ($Payload -ne '{}') { throw 'Use either Payload or InputFile.' }
    $Payload=[IO.File]::ReadAllText((Resolve-Path -LiteralPath $InputFile).Path, $utf8)
}
if (!$Payload.Trim().StartsWith('{')) { throw 'Tool arguments must be a JSON object.' }
$paramsObject=ConvertFrom-Json -InputObject $Payload
if ($Session -and $paramsObject.session_id -and $paramsObject.session_id -cne $Session) { throw 'Conflicting window IDs.' }
if (!$Session -and $paramsObject.session_id) {
    $Session=[string]$paramsObject.session_id
    if ($Session -notmatch '^[a-zA-Z0-9_-]{1,120}$') { throw 'Invalid session_id' }
}
$child=[Diagnostics.Process]::new()
$child.StartInfo.FileName=$Editor
$child.StartInfo.WorkingDirectory=[IO.Path]::GetDirectoryName($Editor)
$mode=if ($Interactive) {'--mcp-live'} else {'--mcp-live-background'}
$child.StartInfo.Arguments=if ($Tool -eq 'sessions') {'--mcp-list-sessions'} elseif ($Session) {"$mode --session=$Session"} else {$mode}
$child.StartInfo.CreateNoWindow=$true
$child.StartInfo.UseShellExecute=$false
$child.StartInfo.RedirectStandardInput=$true
$child.StartInfo.RedirectStandardOutput=$true
$child.StartInfo.StandardOutputEncoding=$utf8
$script:sequence=0
function Read-HachiResponse {
    $task=$child.StandardOutput.ReadLineAsync()
    if (!$task.Wait(45000)) { throw 'No response. Inspect editor_status before retrying a write.' }
    $line=$task.Result
    if (!$line) { throw 'Editor proxy disconnected.' }
    return $line
}
function Invoke-HachiRpc([string]$Method,$Parameters) {
    $script:sequence++
    $msg=@{jsonrpc='2.0';id=$script:sequence;method=$Method;params=$Parameters}
    $bytes=$utf8.GetBytes((ConvertTo-Json -InputObject $msg -Depth 80 -Compress)+[char]10)
    $child.StandardInput.BaseStream.Write($bytes,0,$bytes.Length)
    $child.StandardInput.BaseStream.Flush()
    $reply=ConvertFrom-Json -InputObject (Read-HachiResponse)
    if ($reply.error) { throw $reply.error.message }
    if ($reply.id -ne $script:sequence) { throw 'Out-of-order response.' }
    return $reply.result
}
function Get-HachiText($Result) {
    $value=$Result.content[0].text
    if ($Result.isError) { throw $value }
    return $value
}
try {
    [void]$child.Start()
    if ($Tool -eq 'sessions') { Read-HachiResponse; return }
    $null=Invoke-HachiRpc 'initialize' @{protocolVersion='2025-06-18';capabilities=@{};clientInfo=@{name='HachiAI';version='1'}}
    if ($Tool -eq 'tools' -or $Tool -eq 'schema') {
        $catalog=(Invoke-HachiRpc 'tools/list' @{}).tools
        if ($Tool -eq 'tools') {
            ConvertTo-Json -InputObject @($catalog | ForEach-Object { $_.name }) -Compress
        } else {
            $matching=$catalog | Where-Object { $_.name -ceq $paramsObject.name }
            if (!$matching) { throw 'Use schema with a JSON object containing the tool name in name.' }
            ConvertTo-Json -InputObject $matching -Depth 60
        }
        return
    }
    $text=Get-HachiText (Invoke-HachiRpc 'tools/call' @{name=$Tool;arguments=$paramsObject})
    if (!$NoWait -and $Tool -notin @('editor_job_status','editor_cancel_job') -and $text.TrimStart().StartsWith('{')) {
        $job=ConvertFrom-Json -InputObject $text
        if ($job.job_id -and $job.poll_tool -eq 'editor_job_status') {
            $watch=[Diagnostics.Stopwatch]::StartNew()
            while ($true) {
                if ($watch.Elapsed.TotalSeconds -gt $Timeout) { throw ("Job still pending. Query editor_job_status for "+$job.job_id) }
                Start-Sleep -Milliseconds 120
                $result=Invoke-HachiRpc 'tools/call' @{name='editor_job_status';arguments=@{job_id=$job.job_id}}
                $status=ConvertFrom-Json -InputObject (Get-HachiText $result)
                if ($status.state -eq 'running') { continue }
                if ($status.state -ne 'completed') { throw ($status.state+' '+$status.result.content[0].text) }
                $text=Get-HachiText $status.result
                break
            }
        }
    }
    $text
} finally {
    if ($child.Id) {
        $child.StandardInput.Close()
        [void]$child.WaitForExit(1500)
    }
    $child.Dispose()
}
