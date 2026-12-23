# Removes the BTD 700 ASIO driver. Settings and logs in %LOCALAPPDATA%\BTD700ASIO are kept.
#Requires -RunAsAdministrator
$ErrorActionPreference = 'Stop'

$dir = Join-Path $env:ProgramFiles 'BTD700ASIO'
$dll = Join-Path $dir 'btd700_asio.dll'
$panel = Join-Path $dir 'btd700_panel.exe'
$link = Join-Path ([Environment]::GetFolderPath('CommonPrograms')) 'BTD 700 ASIO Control Panel.lnk'

# Also cleans up after an earlier, incomplete removal.
if (Test-Path -LiteralPath $link -PathType Leaf) { Remove-Item -LiteralPath $link -Force }
if (Test-Path -LiteralPath $panel -PathType Leaf) {
  try { Remove-Item -LiteralPath $panel -Force }
  catch { throw "Could not remove $panel. Close the control panel and run this again. ($_)" }
}
if (-not (Test-Path -LiteralPath $dll -PathType Leaf)) {
  if ((Test-Path -LiteralPath $dir) -and -not (Get-ChildItem -LiteralPath $dir -Force)) { Remove-Item -LiteralPath $dir }
  Write-Host 'The driver is not installed.'
  exit 0
}
$p = Start-Process -FilePath "$env:SystemRoot\System32\regsvr32.exe" -ArgumentList '/u', '/s', "`"$dll`"" -Wait -PassThru
if ($p.ExitCode -ne 0) { throw "regsvr32 /u failed with exit code $($p.ExitCode)." }
try { Remove-Item -LiteralPath $dll -Force }
catch { throw "The driver is unregistered, but $dll is still in use. Close the program using it and run this again. ($_)" }
if (-not (Get-ChildItem -LiteralPath $dir -Force)) { Remove-Item -LiteralPath $dir }
Write-Host 'Uninstalled. Settings and logs are kept in %LOCALAPPDATA%\BTD700ASIO; delete that folder if you do not need them.'
