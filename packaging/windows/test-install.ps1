#Requires -Version 5.1
# Use only with a locally verified installer on a disposable Windows account.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string] $Installer,
    [Parameter(Mandatory)][string] $Stage
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if ($env:OS -ne 'Windows_NT' -or ![Environment]::Is64BitProcess) {
    throw 'Run in 64-bit PowerShell on the target Windows system.'
}
foreach ($path in @($Installer, $Stage)) {
    if ($path -notmatch '^(?:[A-Za-z]:[\\/]|\\\\)') { throw "Use an absolute path for $path" }
}
$Installer = (Get-Item -LiteralPath $Installer).FullName
$Stage = (Get-Item -LiteralPath $Stage).FullName
$manifest = Get-Content -LiteralPath (Join-Path $Stage 'manifest.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$version = [string] $manifest.version

function Get-DllArchitecture([string] $Path) {
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($Path))
    try {
        if ($reader.ReadUInt16() -ne 0x5A4D) { throw 'Missing DOS signature.' }
        $reader.BaseStream.Position = 0x3C
        $reader.BaseStream.Position = $reader.ReadUInt32()
        if ($reader.ReadUInt32() -ne 0x4550) { throw 'Missing PE signature.' }
        $machine = $reader.ReadUInt16()
        if ($machine -eq 0x8664) { return 'x64' }
        if ($machine -eq 0xAA64) { return 'arm64' }
        throw "Unsupported DLL machine type $machine."
    } finally {
        $reader.Dispose()
    }
}

$arch = Get-DllArchitecture (Join-Path $Stage 'SyncthiaNative\syncthia.dll')
if ($version -notmatch '^\d+\.\d+\.\d+$' -or
    [IO.Path]::GetFileName($Installer) -ne "Syncthia-$version-Windows-$arch.exe") {
    throw "Expected the verified Windows $arch installer for the staged version."
}
$expected = @{}
foreach ($name in @('manifest.json', 'Configure.qml', 'Panel.qml', 'Properties.qml', 'Start.qml', 'Stop.qml',
                    'SyncthiaNative\Daemon.qml', 'SyncthiaNative\qmldir', 'SyncthiaNative\syncthia.dll')) {
    $expected[$name] = (Get-FileHash -LiteralPath (Join-Path $Stage $name) -Algorithm SHA256).Hash
}

$local = [Environment]::GetFolderPath('LocalApplicationData')
if (!$local -or !(Test-Path -LiteralPath $local -PathType Container)) { throw 'Missing local profile.' }
$audacity = Join-Path $local 'Audacity'
$app = Join-Path $audacity 'Audacity4'
$extensions = Join-Path $app 'extensions'
$target = Join-Path $extensions 'Syncthia'
$pending = Join-Path $app 'Syncthia.pending'
$previous = Join-Path $app 'Syncthia.previous'
$settings = Join-Path $local 'Syncthia'
$ini = Join-Path $settings 'Syncthia.ini'
$other = Join-Path $extensions ("Syncthia-test-" + [guid]::NewGuid() + '.txt')
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\RuminantAudioWorks.Syncthia'
$uninstaller = Join-Path $target 'Uninstall.exe'
$dll = Join-Path $target 'SyncthiaNative\syncthia.dll'

function Assert-AudacityClosed {
    if (Get-Process -Name 'Audacity*' -ErrorAction SilentlyContinue) {
        throw 'Quit Audacity before testing the installer.'
    }
}

function Invoke-Setup([string] $Path, [int] $ExpectedCode) {
    Assert-AudacityClosed
    $process = Start-Process -FilePath $Path -ArgumentList '/S' -WorkingDirectory $local -PassThru -Wait
    if ($process.ExitCode -ne $ExpectedCode) {
        throw "$Path exited with $($process.ExitCode), expected $ExpectedCode."
    }
}

function Assert-Installed {
    $registration = Get-ItemProperty -LiteralPath $key
    if ($registration.DisplayVersion -ne $version -or $registration.InstallLocation -ne $target -or
        $registration.UninstallString -ne ('"' + $uninstaller + '"') -or
        !(Test-Path -LiteralPath $uninstaller -PathType Leaf)) {
        throw 'Installer registration mismatch.'
    }
    foreach ($name in $expected.Keys) {
        $actual = (Get-FileHash -LiteralPath (Join-Path $target $name) -Algorithm SHA256).Hash
        if ($actual -ne $expected[$name]) { throw "Changed payload file $name" }
    }
    if ((Test-Path -LiteralPath $pending) -or (Test-Path -LiteralPath $previous)) {
        throw 'Unexpected Syncthia staging directories.'
    }
}

function Assert-Preserved {
    foreach ($path in $sentinels.Keys) {
        if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $sentinels[$path]) {
            throw "Installer changed $path"
        }
    }
}

Assert-AudacityClosed
$created = @()
foreach ($dir in @($audacity, $app, $extensions)) {
    if (!(Test-Path -LiteralPath $dir)) {
        $created = @($dir) + $created
    } elseif ((Get-Item -Force -LiteralPath $dir).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "Refusing a redirected directory at $dir"
    }
}
foreach ($path in @($target, $settings, $pending, $previous, $key)) {
    if (Test-Path -LiteralPath $path) { throw "Refusing existing setup at $path" }
}

$sentinels = @{}
$installed = $false
Write-Output "Installer SHA256 $((Get-FileHash -LiteralPath $Installer -Algorithm SHA256).Hash)"
try {
    Invoke-Setup $Installer 0
    $installed = $true
    Assert-Installed
    Write-Output "Installed $version ($arch) at $target"
    Write-Output "DLL SHA256 $($expected['SyncthiaNative\syncthia.dll'])"

    # Only write a new test profile. Never open or overwrite existing settings.
    New-Item -ItemType Directory -Path $settings | Out-Null
    $created = @($settings) + $created
    foreach ($path in @($ini, $other)) {
        New-Item -ItemType File -Path $path -Value "[MIDI]$([Environment]::NewLine)DelayTenthsMs=135" | Out-Null
        $sentinels[$path] = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    }

    $lock = [IO.File]::Open($dll, 'Open', 'Read', 'None')
    try { Invoke-Setup $Installer 1 } finally { $lock.Dispose() }
    Assert-Installed
    Assert-Preserved
    Write-Output 'Locked DLL update refused. Installation and user files preserved.'

    Invoke-Setup $Installer 0
    Assert-Installed
    Assert-Preserved
    Write-Output 'Same-version reinstall passed.'
} finally {
    try {
        if ($installed) {
            Invoke-Setup $uninstaller 0
            foreach ($path in @($target, $key, $pending, $previous)) {
                if (Test-Path -LiteralPath $path) { throw "Incomplete removal at $path" }
            }
            Assert-Preserved
            Write-Output 'Uninstalled. Registration removed and user files preserved.'
        }
    } finally {
        foreach ($path in $sentinels.Keys) {
            if ((Test-Path -LiteralPath $path -PathType Leaf) -and
                (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -eq $sentinels[$path]) {
                Remove-Item -LiteralPath $path
            }
        }
        foreach ($dir in $created) {
            if ((Test-Path -LiteralPath $dir -PathType Container) -and
                !(Get-ChildItem -LiteralPath $dir -Force)) {
                [IO.Directory]::Delete($dir)
            }
        }
    }
}
Write-Output 'Installer checks passed. Test files removed.'
