param([string]$ArduinoCli)
. "$PSScriptRoot\common.ps1"
$cli = Get-ArduinoCli $ArduinoCli
Invoke-Checked $cli @('lib','list')
Invoke-Checked $cli @('core','list')
