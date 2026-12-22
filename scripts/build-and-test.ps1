# Build, host-test, and package XTEink X4 Pro custom firmware via WSL
$ErrorActionPreference = "Stop"
$proj = Split-Path -Parent $PSScriptRoot
Set-Location $proj

$projSlash = $proj -replace '\\', '/'
$wslProj = ((wsl -- wslpath -a "$projSlash") -join "`n").Trim()
if ($LASTEXITCODE -ne 0 -or -not $wslProj -or $wslProj -eq "/") {
  throw "Could not resolve valid WSL path for $proj (got '$wslProj')"
}

Write-Host "=== 1. Regenerating I18n ===" -ForegroundColor Cyan
python scripts/gen_i18n.py lib/I18n/translations lib/I18n
if ($LASTEXITCODE -ne 0) { throw "gen_i18n.py failed ($LASTEXITCODE)" }

Write-Host "=== 2. Running Host CTest Suite & PlatformIO x4pro Build in WSL ===" -ForegroundColor Cyan
$bashCmd = @"
set -euo pipefail
export PATH="`$HOME/.local/bin:`$PATH"
SRC_DIR="$wslProj"
if [ -z "`$SRC_DIR" ] || [ "`$SRC_DIR" = "/" ] || [ ! -f "`$SRC_DIR/platformio.ini" ]; then
  echo "Invalid SRC_DIR: `$SRC_DIR" >&2
  exit 1
fi
mkdir -p /tmp/xteink-pio-src
rsync -rlt --checksum --delete --exclude .git --exclude .pio --exclude artifacts "`$SRC_DIR/" /tmp/xteink-pio-src/
cd /tmp/xteink-pio-src
cmake -S test -B /tmp/xteink-host-tests -G Ninja
cmake --build /tmp/xteink-host-tests -j 4
ctest --test-dir /tmp/xteink-host-tests --output-on-failure -j 4
pio run -e x4pro -j 4
esptool --chip esp32s3 image-info .pio/build/x4pro/firmware.bin > /tmp/xteink-image-info.txt
mkdir -p "`$SRC_DIR/artifacts"
cp .pio/build/x4pro/firmware.bin "`$SRC_DIR/artifacts/XTEink-X4-Pro-FreeInk-Custom.bin"
"@ -replace "`r", ""

$bashCmd | wsl -e bash -s
if ($LASTEXITCODE -ne 0) { throw "WSL build/test failed ($LASTEXITCODE)" }

New-Item -ItemType Directory -Path "$proj\artifacts" -Force | Out-Null
wsl -e cat /tmp/xteink-image-info.txt | Set-Content -Path "$proj\artifacts\image-info.txt" -Encoding UTF8
$bin = "$proj\artifacts\XTEink-X4-Pro-FreeInk-Custom.bin"
$hash = (Get-FileHash -Algorithm SHA256 $bin).Hash.ToLower()
"$hash  XTEink-X4-Pro-FreeInk-Custom.bin" | Set-Content -Path "$proj\artifacts\SHA256SUMS" -Encoding ascii

Write-Host "=== DONE ===" -ForegroundColor Green
Write-Host "Binary : $bin ($((Get-Item $bin).Length) bytes)"
Write-Host "SHA-256: $hash"
