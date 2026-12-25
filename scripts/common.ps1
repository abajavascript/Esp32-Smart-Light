$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
$Core = Join-Path $env:LOCALAPPDATA 'Arduino15\packages\esp32\hardware\esp32\2.0.17'
$Esptool = Join-Path $env:LOCALAPPDATA 'Arduino15\packages\esp32\tools\esptool_py\4.5.1\esptool.exe'
$Build = Join-Path $Root 'build'
$Firmware = Join-Path $Build 'Esp32-Smart-Light.ino.bin'
function Invoke-Checked { param([string]$Executable, [string[]]$Arguments) & $Executable @Arguments; if ($LASTEXITCODE -ne 0) { throw "Command failed: $Executable ($LASTEXITCODE)" } }
function Get-ArduinoCli {
 param([string]$Path)
 if ($Path) { if (!(Test-Path $Path)) { throw "Arduino CLI not found: $Path" }; return $Path }
 $command = Get-Command arduino-cli.exe -ErrorAction SilentlyContinue
 if ($command) { return $command.Source }
 $candidates = @("$env:ProgramFiles\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe", "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe")
 foreach ($candidate in $candidates) { if (Test-Path $candidate) { return $candidate } }
 throw 'Arduino CLI not found. Supply -ArduinoCli with its full path.'
}
function Assert-File { param([string]$Path) if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Missing file: $Path" } }
function Assert-Layout {
 $partition = Join-Path $Build 'Esp32-Smart-Light.ino.partitions.bin'
 Assert-File $partition; Assert-File $Firmware
 $table = & python (Join-Path $Core 'tools\gen_esp32part.py') $partition
 if ($LASTEXITCODE -ne 0) { throw 'Partition decoding failed' }
 foreach ($entry in @('nvs,data,nvs,0x9000,20K,','otadata,data,ota,0xe000,8K,','app0,app,ota_0,0x10000,1280K,','app1,app,ota_1,0x150000,1280K,')) { if ($table -notcontains $entry) { throw "Unexpected partition layout: $entry" } }
 if ((Get-Item $Firmware).Length -gt 1310720) { throw 'Firmware exceeds OTA slot' }
}
