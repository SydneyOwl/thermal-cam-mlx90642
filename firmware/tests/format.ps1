$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    $pio = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $HOME '.platformio' }
    $ff = Join-Path $pio 'packages/framework-espidf/components/fatfs/src'
    $stubs = '.pio/host/format'
    New-Item -ItemType Directory -Force "$stubs/freertos","$stubs/sys" | Out-Null
    foreach ($h in @('freertos/FreeRTOS.h','freertos/semphr.h','sys/param.h')) {
        Set-Content -LiteralPath "$stubs/$h" -Encoding ascii '/* Single thread with in-memory disk */'
    }
    @'
#define MIN(a,b) ((a)<(b)?(a):(b))
#define MAX(a,b) ((a)>(b)?(a):(b))
#define CONFIG_FATFS_LFN_HEAP 1
#define CONFIG_FATFS_API_ENCODING_UTF_8 1
#define CONFIG_FATFS_MAX_LFN 255
#define CONFIG_FATFS_CODEPAGE 437
#define CONFIG_FATFS_VOLUME_COUNT 2
#define CONFIG_FATFS_PER_FILE_CACHE 1
#define CONFIG_WL_SECTOR_SIZE 4096
'@ | Set-Content -LiteralPath "$stubs/sdkconfig.h" -Encoding ascii
    zig cc -std=c11 -O2 -Isrc -I $stubs -I $ff tests/fat_format.c "$ff/ff.c" "$ff/ffunicode.c" -o .pio/host/format-test.exe
    if ($LASTEXITCODE) { throw 'FatFs host compile failed' }
    & ./.pio/host/format-test.exe
    if ($LASTEXITCODE) { throw 'FatFs test failed' }
} finally { Pop-Location }
