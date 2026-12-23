# Removes the BTD 700 ASIO driver. Settings and logs in %LOCALAPPDATA%\BTD700ASIO are kept.
#Requires -RunAsAdministrator
$ErrorActionPreference = 'Stop'

$dir = Join-Path $env:ProgramFiles 'BTD700ASIO'
$dll = Join-Path $dir 'btd700_asio.dll'
if (-not (Test-Path -LiteralPath $dll -PathType Leaf)) { Write-Host "Not installed: $dll does not exist."; exit 0 }
$p = Start-Process -FilePath "$env:SystemRoot\System32\regsvr32.exe" -ArgumentList '/u', '/s', "`"$dll`"" -Wait -PassThru
if ($p.ExitCode -ne 0) { throw "regsvr32 /u failed with exit code $($p.ExitCode)." }
try { Remove-Item -LiteralPath $dll -Force }
catch { throw "The driver is unregistered, but $dll is still in use. Close the program using it and run this again. ($_)" }
$panel = Join-Path $dir 'btd700_panel.exe'
if (Test-Path -LiteralPath $panel -PathType Leaf) { Remove-Item -LiteralPath $panel -Force }
if (-not (Get-ChildItem -LiteralPath $dir -Force)) { Remove-Item -LiteralPath $dir }
Write-Host 'Uninstalled.'
