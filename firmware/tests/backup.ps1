$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    $pio = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $HOME '.platformio' }
    $idf = Join-Path $pio 'packages/framework-espidf/components'
    $json = Join-Path $idf 'json/cJSON'
    $tls = Join-Path $idf 'mbedtls/mbedtls'
    $stubs = '.pio/host/backup-stubs'
    New-Item -ItemType Directory -Force $stubs | Out-Null
    foreach ($header in @('rd_config.h','esp_crt_bundle.h','esp_heap_caps.h','esp_http_client.h',
            'esp_partition.h','esp_timer.h','esp_random.h','esp_mac.h','esp_rom_crc.h')) {
        Set-Content -LiteralPath (Join-Path $stubs $header) -Encoding ascii '#include "backup_stubs.h"'
    }
    @'
#define MBEDTLS_AES_C
#define MBEDTLS_CIPHER_C
#define MBEDTLS_GCM_C
#define MBEDTLS_MD_C
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_SHA256_C
'@ | Set-Content -LiteralPath "$stubs/test_tls_config.h" -Encoding ascii
    $sources = @('tests/backup_test.c','src/rd_backup.c','src/nvs_image.c',"$json/cJSON.c")
    foreach ($lib in @('md','sha256','cipher','cipher_wrap','gcm','aes','constant_time','platform','platform_util')) {
        $sources += "$tls/library/$lib.c"
    }
    zig cc -O2 -UNDEBUG -std=c11 -Wall -Wextra -Werror '-DMBEDTLS_CONFIG_FILE="test_tls_config.h"' `
        -Isrc -Itests -I $stubs -I $json -I "$tls/include" @sources -o .pio/host/backup-test.exe
    if ($LASTEXITCODE) { throw 'Backup test compile failed' }
    & ./.pio/host/backup-test.exe
    if ($LASTEXITCODE) { throw 'Backup tests failed' }
    node tests/backup_check.mjs
    if ($LASTEXITCODE) { throw 'Backup envelope verification failed' }
} finally { Pop-Location }
