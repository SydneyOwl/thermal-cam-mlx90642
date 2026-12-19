$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    New-Item -ItemType Directory -Force .pio/host/photo-recovery | Out-Null
    $sources = @('tests/bench.c','src/archive.c','src/spectrum.c','src/instrument.c','src/thermal.c','src/screen_regions.c','src/battery.c','src/ui.c','src/controls.c','src/calibration.c','src/sensor.c','components/melexis/MLX90642.c')
    $sources += @('tests/factory_test.c','src/preferences.c','src/trend.c')
    $sources += @('tests/remote_command_test.c','src/remote_command.c')
    $sources += @('tests/screen_spi.c','src/screen.c')
    $screenStubs = '.pio/host/screen-spi-stubs'
    New-Item -ItemType Directory -Force "$screenStubs/driver", "$screenStubs/freertos" | Out-Null
    foreach ($header in @('driver/gpio.h','driver/ledc.h','driver/spi_master.h','esp_heap_caps.h',
                          'freertos/FreeRTOS.h','freertos/task.h')) {
        Set-Content -LiteralPath (Join-Path $screenStubs $header) -Encoding ascii '#include "screen_spi_stubs.h"'
    }
    zig cc -O2 -std=c11 -Wall -Wextra -Werror -Isrc -Icomponents/melexis -Itests/nvs_stub -Itests -I $screenStubs @sources -o .pio/host/bench.exe
    if ($LASTEXITCODE) { throw 'Host compile failed' }
    & ./.pio/host/bench.exe
    if ($LASTEXITCODE) { throw 'Host tests failed' }
} finally { Pop-Location }
