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
if (-not (Test-Path -LiteralPath $panelSrc -PathType Leaf)) { throw "Control panel not found: $panelSrc. Build the whole project first (see README.md)." }
try { Copy-Item -LiteralPath $panelSrc -Destination $panelDst -Force }
catch { throw "Could not replace $panelDst. Close the control panel, then try again. ($_)" }

$p = Start-Process -FilePath "$env:SystemRoot\System32\regsvr32.exe" -ArgumentList '/s', "`"$dll`"" -Wait -PassThru
if ($p.ExitCode -ne 0) { throw "regsvr32 failed with exit code $($p.ExitCode)." }
Write-Host "Installed: $dll"

$link = Join-Path ([Environment]::GetFolderPath('CommonPrograms')) 'BTD 700 ASIO Control Panel.lnk'
$lnk = (New-Object -ComObject WScript.Shell).CreateShortcut($link)
$lnk.TargetPath = $panelDst
$lnk.WorkingDirectory = $dir
$lnk.Description = 'Status and settings of the BTD 700 ASIO driver'
$lnk.Save()
Write-Host "Control panel: Start menu > BTD 700 ASIO Control Panel"
Write-Host "Choose 'BTD 700 ASIO' in your audio program (restart the program if it was open)."
