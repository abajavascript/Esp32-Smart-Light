param([string]$ArduinoCli)
. "$PSScriptRoot\common.ps1"
$cli = Get-ArduinoCli $ArduinoCli
Assert-File $Esptool
Invoke-Checked $cli @('compile','--fqbn','esp32:esp32:esp32:PartitionScheme=default,FlashSize=4M','--output-dir',$Build,$Root)
Assert-Layout
Invoke-Checked $Esptool @('--chip','esp32','merge_bin','-o',(Join-Path $Build 'firmware.merged.bin'),'0x1000',(Join-Path $Build 'Esp32-Smart-Light.ino.bootloader.bin'),'0x8000',(Join-Path $Build 'Esp32-Smart-Light.ino.partitions.bin'),'0xe000',(Join-Path $Core 'tools\partitions\boot_app0.bin'),'0x10000',$Firmware)
