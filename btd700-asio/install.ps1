# Registers the BTD 700 ASIO driver for all users. Run from an elevated PowerShell.
#Requires -RunAsAdministrator
param([string]$Source = (Join-Path $PSScriptRoot 'build\Release\btd700_asio.dll'))
$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $Source -PathType Leaf)) { throw "Driver not found: $Source. Build it first (see README.md)." }
# Program Files is writable by administrators only, so other programs cannot swap the registered DLL.
$dir = Join-Path $env:ProgramFiles 'BTD700ASIO'
$dll = Join-Path $dir 'btd700_asio.dll'
New-Item -ItemType Directory -Force -Path $dir | Out-Null
try { Copy-Item -LiteralPath $Source -Destination $dll -Force }
catch { throw "Could not replace $dll. Close every program that uses the driver, then try again. ($_)" }

$panelSrc = Join-Path (Split-Path -Parent $Source) 'btd700_panel.exe'
$panelDst = Join-Path $dir 'btd700_panel.exe'
if (Test-Path -LiteralPath $panelSrc -PathType Leaf) {
  Copy-Item -LiteralPath $panelSrc -Destination $panelDst -Force
}

$p = Start-Process -FilePath "$env:SystemRoot\System32\regsvr32.exe" -ArgumentList '/s', "`"$dll`"" -Wait -PassThru
if ($p.ExitCode -ne 0) { throw "regsvr32 failed with exit code $($p.ExitCode)." }
Write-Host "Installed: $dll"
if (Test-Path -LiteralPath $panelDst -PathType Leaf) { Write-Host "Control panel: $panelDst" }
Write-Host "Choose 'BTD 700 ASIO' in your audio program (restart the program if it was open)."
