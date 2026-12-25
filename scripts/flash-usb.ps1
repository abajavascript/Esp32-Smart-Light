param([string]$Port='COM5',[int]$Baud=460800,[switch]$Erase)
. "$PSScriptRoot\common.ps1"
Assert-Layout
$bootloader = Join-Path $Build 'Esp32-Smart-Light.ino.bootloader.bin'
$partitions = Join-Path $Build 'Esp32-Smart-Light.ino.partitions.bin'
$bootApp = Join-Path $Core 'tools\partitions\boot_app0.bin'
foreach ($file in @($Esptool,$bootloader,$partitions,$bootApp)) { Assert-File $file }
if ($Erase) { & "$PSScriptRoot\erase-flash.ps1" -Port $Port }
Invoke-Checked $Esptool @('--chip','esp32','--port',$Port,'--baud',"$Baud",'--before','default_reset','--after','hard_reset','write_flash','-z','--flash_mode','keep','--flash_freq','keep','--flash_size','keep','0x1000',$bootloader,'0x8000',$partitions,'0xe000',$bootApp,'0x10000',$Firmware)
