param([string]$Port='COM5',[int]$Baud=115200)
. "$PSScriptRoot\common.ps1"
Invoke-Checked 'python' @('-m','serial.tools.miniterm',$Port,"$Baud")
