# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2025-2026 lepczynski-cloud

[CmdletBinding()]
param()

$ErrorActionPreference = "Stop"
$ScriptRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$ProjectRoot = Split-Path -Parent $ScriptRoot
$Target = Join-Path $ProjectRoot "START_VOICE_SERVER.cmd"

if (-not (Test-Path $Target)) {
    throw "Launcher not found: $Target"
}

$Desktop = [Environment]::GetFolderPath("Desktop")
$ShortcutPath = Join-Path $Desktop "Local Desk AI Voice Server.lnk"
$Shell = New-Object -ComObject WScript.Shell
$Shortcut = $Shell.CreateShortcut($ShortcutPath)
$Shortcut.TargetPath = $Target
$Shortcut.WorkingDirectory = $ProjectRoot
$Shortcut.Description = "Start the Local Desk AI voice server on demand"
$Shortcut.IconLocation = "$env:SystemRoot\System32\shell32.dll,220"
$Shortcut.Save()

Write-Host "Desktop shortcut created:" -ForegroundColor Green
Write-Host $ShortcutPath
Write-Host "Double-click it whenever you want Voice. Closing its console window stops the server."
