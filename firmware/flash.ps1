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
$worker = Join-Path $PSScriptRoot '..\tools\flasher\upgrade.py'
if (!$Package) {
    if (!$Version) {
        $build = if ($Native) { 'build' } else { '.pio/build/es3x28p' }
        $description = Join-Path $PSScriptRoot "$build/project_description.json"
        $Version = (Get-Content -Raw -LiteralPath $description | ConvertFrom-Json).project_version
        if ($Version -notmatch '^\d{1,3}\.\d{1,3}\.\d{1,3}$') { throw 'Specify -Version or -Package.' }
    }
    $name = "mlx90642-es3x28p-v$Version"
    $zip = Join-Path $PSScriptRoot "release\$name-usb.zip"
    if (!$Native -and (Test-Path -LiteralPath $zip)) {
        $Package = $zip
    } else {
        $base = if ($Native) { 'release' } else { 'release\platformio' }
        $Package = Join-Path $PSScriptRoot "$base\v$Version"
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
