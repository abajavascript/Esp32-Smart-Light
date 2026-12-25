param([string]$Port='COM5')
. "$PSScriptRoot\common.ps1"
# Verify the connected device's actual partition table before erasing.
$temp = [System.IO.Path]::GetTempFileName()
try {
 Invoke-Checked $Esptool @('--chip','esp32','--port',$Port,'read_flash','0x8000','0x1000',$temp)
 $table = & python (Join-Path $Core 'tools\gen_esp32part.py') $temp
 if ($LASTEXITCODE -ne 0 -or $table -notcontains 'nvs,data,nvs,0x9000,20K,') { throw 'Unexpected NVS layout' }
 if ((Read-Host "Erase ALL NVS settings on $Port? Type ERASE") -cne 'ERASE') { throw 'Erase cancelled' }
 Invoke-Checked $Esptool @('--chip','esp32','--port',$Port,'erase_region','0x9000','0x5000')
} finally { Remove-Item $temp -ErrorAction SilentlyContinue }
