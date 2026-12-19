$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    $pio = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $HOME '.platformio' }
    New-Item -ItemType Directory -Force .pio/host | Out-Null
    zig cc -std=c11 -O2 -Wall -Wextra -Werror -Isrc tests/ftp_host.c src/ftp_server.c -lws2_32 -o .pio/host/ftp-test.exe
    if ($LASTEXITCODE) { throw 'FTP host compile failed' }
    & (Join-Path $pio "penv/Scripts/python.exe") -B -X utf8 tests/ftp_test.py
    if ($LASTEXITCODE) { throw 'FTP tests failed' }
} finally { Pop-Location }
