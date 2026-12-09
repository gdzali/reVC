# Windows version of deploy.sh: copy runtime libs and gamefiles to a jailbroken PS5,
# send reVC.elf to elfldr, or fetch the log. Needs ftpsrv (2121) and elfldr (9021).
#   .\scripts\ps5\deploy.ps1 <ps5-ip> [libs|gamefiles|run|all|log] [-Elf path] [-LibDir path]
param(
    [Parameter(Mandatory = $true)][string]$PS5Host,
    [string]$What = 'run',
    [string]$Elf = 'build-ps5/src/reVC.elf',
    [string]$LibDir = 'ps5-out/lib',
    [string]$DataDir = '/data/reVC'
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
switch ($What) {
    'libs' { Deploy-Libs } 'gamefiles' { Deploy-Gamefiles } 'run' { Start-Payload } 'log' { Get-Log }
    'all' { Deploy-Libs; Deploy-Gamefiles; Start-Payload }
    default { throw "unknown step $What" }
}
