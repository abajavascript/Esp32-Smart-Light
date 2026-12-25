param([string]$Port='COM5')
. "$PSScriptRoot\common.ps1"
if ((Read-Host "Erase ALL flash on $Port? Type ERASE") -cne 'ERASE') { throw 'Erase cancelled' }
Invoke-Checked $Esptool @('--chip','esp32','--port',$Port,'erase_flash')
