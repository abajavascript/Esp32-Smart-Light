param([string]$Port='COM5')
. "$PSScriptRoot\common.ps1"
Invoke-Checked $Esptool @('--chip','esp32','--port',$Port,'flash_id')
