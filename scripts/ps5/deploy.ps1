# Windows version of deploy.sh: copy runtime libs and gamefiles to a jailbroken PS5,
# send reVC.elf to elfldr, or fetch the log. Needs ftpsrv (2121) and elfldr (9021).
#   .\scripts\ps5\deploy.ps1 <ps5-ip> [libs|gamefiles|run|all|log|titlelog|titleindex] [-Elf path] [-LibDir path]
param(
    [Parameter(Mandatory = $true)][string]$PS5Host,
    [string]$What = 'run',
    [string]$Elf = 'build-ps5/src/reVC.elf',
    [string]$LibDir = 'ps5-out/lib',
    [string]$DataDir = '/data/reVC',
    [string]$TitleDir = '/data/homebrew/PPSA97300'
)
$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..\..')
$ftp = "ftp://${PS5Host}:2121"

function Send-Ftp($local, $remote) {
    Write-Host "upload $remote"
    curl.exe -sS --ftp-create-dirs -T $local "$ftp$remote"
    if ($LASTEXITCODE) { throw "FTP upload failed: $remote" }
}
function Deploy-Libs {
    foreach ($f in 'libGL.so.1', 'libEGL.so.1', 'libGLESv2.so.2', 'libgallium-26.2.0.so', 'libvulkan.so.1') {
        Send-Ftp (Join-Path $LibDir $f) "/user/homebrew/lib/$f"
    }
}
function Deploy-Gamefiles {
    $root = (Resolve-Path 'gamefiles').Path
    Get-ChildItem $root -Recurse -File | ForEach-Object {
        $rel = $_.FullName.Substring($root.Length + 1).Replace('\', '/')
        Send-Ftp $_.FullName "$DataDir/$rel"
    }
}
function Start-Payload {
    # elfldr takes the raw ELF on a TCP socket.
    $bytes = [IO.File]::ReadAllBytes((Resolve-Path $Elf))
    $c = New-Object Net.Sockets.TcpClient($PS5Host, 9021)
    $s = $c.GetStream(); $s.Write($bytes, 0, $bytes.Length); $s.Flush(); $c.Close()
    Write-Host "sent $Elf ($($bytes.Length) bytes) to ${PS5Host}:9021"
}
function Get-Log {
    New-Item -ItemType Directory -Force ps5-logs | Out-Null
    foreach ($f in 'revc.log', 'revc.log.old') {
        curl.exe -sS -o "ps5-logs/$f" "$ftp$DataDir/$f"
        if (-not $LASTEXITCODE) { Write-Host "saved ps5-logs/$f" }
    }
}
# Installed title: its log lives in /download0 (a disk image), so the title
# serves it on TCP 9030 (previous run first, then the current one).
function Get-TitleLog {
    New-Item -ItemType Directory -Force ps5-logs | Out-Null
    $c = New-Object Net.Sockets.TcpClient($PS5Host, 9030)
    $s = $c.GetStream(); $ms = New-Object IO.MemoryStream
    $s.CopyTo($ms); $c.Close()
    [IO.File]::WriteAllBytes((Join-Path (Get-Location) 'ps5-logs/title.log'), $ms.ToArray())
    "saved ps5-logs/title.log ($($ms.Length) bytes)"
}
# Lists the title folder as it is on the console and stores the exact names in
# revc_files.txt there: reVC looks up the case of a name in it. Run it again
# after adding or renaming game files.
function Get-FtpFiles($dir) {
    $lines = curl.exe -sS "$ftp$TitleDir/$dir"
    if ($LASTEXITCODE) { throw "FTP listing failed: $TitleDir/$dir" }
    foreach ($l in $lines) {
        if ($l -notmatch '^([d-])\S+\s+\d+\s+\S+\s+\S+\s+\d+\s+\S+\s+\d+\s+\S+\s(.+)$') { continue }
        $type = $Matches[1]; $name = $Matches[2].TrimEnd("`r")
        if ($name -eq '.' -or $name -eq '..') { continue }
        if ($type -eq 'd') { Get-FtpFiles "$dir$name/" } else { "$dir$name" }
    }
}
function Deploy-TitleIndex {
    $files = @(Get-FtpFiles '')
    if ($files.Count -eq 0) { throw "no files found in $TitleDir" }
    $tmp = [IO.Path]::GetTempFileName()
    [IO.File]::WriteAllText($tmp, (($files -join "`n") + "`n"), (New-Object Text.UTF8Encoding $false))
    Send-Ftp $tmp "$TitleDir/revc_files.txt"
    Remove-Item $tmp
    "listed $($files.Count) files"
}

switch ($What) {
    'libs' { Deploy-Libs } 'gamefiles' { Deploy-Gamefiles } 'run' { Start-Payload } 'log' { Get-Log } 'titlelog' { Get-TitleLog } 'titleindex' { Deploy-TitleIndex }
    'all' { Deploy-Libs; Deploy-Gamefiles; Start-Payload }
    default { throw "unknown step $What" }
}
