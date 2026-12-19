# Use the checked USB application writer for existing devices.
[CmdletBinding(SupportsShouldProcess)]
param(
    [Parameter(Mandatory)][ValidatePattern('^COM[1-9][0-9]*$')][string]$Port,
    [ValidateSet(115200,460800)][int]$Baud = 460800,
    [string]$Package,
    [ValidatePattern('^\d+\.\d+\.\d+(-(alpha|beta)\d+)?$')][string]$Version,
    [switch]$Native
)
$ErrorActionPreference = 'Stop'
$worker = Join-Path $PSScriptRoot 'upgrade.py'
if (!(Test-Path -LiteralPath $worker)) {
    $worker = Join-Path $PSScriptRoot '..\tools\flasher\upgrade.py'
}
if (!$Package) {
    $versionFile = Join-Path $PSScriptRoot 'VERSION.txt'
    if (Test-Path -LiteralPath $versionFile) {
        $included = (Get-Content -LiteralPath $versionFile -Raw).Trim()
        if ($Version -and $Version -ne $included) { throw 'Wrong bundle version.' }
        $Package = $PSScriptRoot
    } else {
        if (!$Version) {
            $Version = [regex]::Match((Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'CMakeLists.txt')),
                'set\(PROJECT_VER "([^"]+)"\)').Groups[1].Value
        }
        $name = "mlx90642-es3x28p-v$Version"
        $zip = Join-Path $PSScriptRoot "release\$name-usb.zip"
        if (!$Native -and (Test-Path -LiteralPath $zip)) {
            $Package = $zip
        } else {
            $base = if ($Native) { 'release' } else { 'release\platformio' }
            $folder = Join-Path $PSScriptRoot "$base\v$Version"
            $legacy = Join-Path $folder "$name-app.bin"
            $Package = if (Test-Path -LiteralPath (Join-Path $folder 'VERSION.txt')) { $folder } else { $legacy }
        }
    }
}
$packagePath = (Resolve-Path -LiteralPath $Package).Path
$pioRoot = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $HOME '.platformio' }
$python = Join-Path $pioRoot 'penv\Scripts\python.exe'
if (!(Test-Path -LiteralPath $python)) { throw 'PlatformIO Python was not found.' }
if ($PSCmdlet.ShouldProcess("$Port ($packagePath)", 'Verify device and write the USB upgrade while preserving settings and SD files')) {
    & $python -I -B -u -X utf8 $worker cli $Port $Baud $packagePath
    if ($LASTEXITCODE) { throw 'USB upgrade failed. See the check or readback result above.' }
}
