param([Parameter(Mandatory=$true)][string]$IP,[int]$Port=3232,[string]$FirmwarePath)
. "$PSScriptRoot\common.ps1"
if ($FirmwarePath) { $Firmware = (Resolve-Path $FirmwarePath).Path }
Assert-File $Firmware
if ((Get-Item $Firmware).Length -gt 1310720) { throw 'Firmware exceeds OTA slot' }
Invoke-Checked $Esptool @('--chip','esp32','image_info',$Firmware)
$securePassword = Read-Host 'ArduinoOTA password' -AsSecureString
$password = [System.Net.NetworkCredential]::new('', $securePassword).Password
try { Invoke-Checked 'python' @((Join-Path $Core 'tools\espota.py'),'-i',$IP,'-p',"$Port",'-a',$password,'-f',$Firmware) } finally { Remove-Variable password,securePassword -ErrorAction SilentlyContinue }
