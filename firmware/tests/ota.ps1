$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    $pio = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $HOME '.platformio' }
    $idf = Join-Path $pio 'packages/framework-espidf/components'
    $json = Join-Path $idf 'json/cJSON'
    $tls = Join-Path $idf 'mbedtls/mbedtls'
    New-Item -ItemType Directory -Force .pio/host | Out-Null
    $core = @('src/controls.c','src/ui.c',
        'src/calibration.c','src/thermal.c','src/spectrum.c','src/battery.c','src/archive.c',
        'src/trend.c')
    zig cc -O2 -UNDEBUG -DUI_NETWORK -std=c11 -Wall -Wextra -Werror -Isrc -Icomponents/melexis tests/ota_history.c src/network_controls.c @core -o .pio/host/ota-history.exe
    if ($LASTEXITCODE) { throw 'OTA history test compile failed' }
    & ./.pio/host/ota-history.exe
    if ($LASTEXITCODE) { throw 'OTA history tests failed' }
    $sources = @('tests/ota_manifest.c','src/rd_manifest.c','components/monocypher/monocypher.c',
        'components/monocypher/monocypher-ed25519.c', (Join-Path $json 'cJSON.c'),
        (Join-Path $tls 'library/base64.c'), (Join-Path $tls 'library/constant_time.c'))
    zig cc -O2 -UNDEBUG -std=c11 -Isrc -Icomponents/monocypher -I $json -I (Join-Path $tls 'include') @sources -o .pio/host/ota-manifest.exe
    if ($LASTEXITCODE) { throw 'Manifest test compile failed' }
    & ./.pio/host/ota-manifest.exe
    if ($LASTEXITCODE) { throw 'Manifest tests failed' }

    $stubs = '.pio/host/ota-download-stubs'
    New-Item -ItemType Directory -Force $stubs | Out-Null
    @('rd_config.h','esp_crt_bundle.h','esp_heap_caps.h','esp_http_client.h','esp_log.h',
      'esp_netif_sntp.h','esp_ota_ops.h','esp_partition.h','esp_timer.h','esp_wifi.h') | ForEach-Object {
        Set-Content -LiteralPath (Join-Path $stubs $_) -Encoding ascii '#include "ota_download_stubs.h"'
    }
    Set-Content -LiteralPath (Join-Path $stubs 'sdkconfig.h') -Encoding ascii '/* Host image format defaults. */'
    $includes = @('-Isrc','-Itests','-I',$stubs,'-I',(Join-Path $tls 'include'),
        '-I',(Join-Path $idf 'bootloader_support/include'),'-I',(Join-Path $idf 'esp_app_format/include'),
        '-I',(Join-Path $idf 'esp_common/include'))
    $sources = @('tests/ota_download.c','src/rd_ota.c',(Join-Path $tls 'library/sha256.c'),
        (Join-Path $tls 'library/platform_util.c'))
    zig cc -O2 -std=c11 -Wall -Wextra -Werror @includes @sources -o .pio/host/ota-download.exe
    if ($LASTEXITCODE) { throw 'OTA download test compile failed' }
    & ./.pio/host/ota-download.exe
    if ($LASTEXITCODE) { throw 'OTA download tests failed' }
} finally { Pop-Location }
