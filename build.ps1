$ErrorActionPreference = "Stop"

arduino-cli compile `
    --fqbn "esp32:esp32:esp32" `
    --output-dir "$PSScriptRoot\build" `
    "$PSScriptRoot"

exit $LASTEXITCODE
