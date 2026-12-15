[CmdletBinding()]
param(
    [string]$BuildDir = "build-gui-release",
    [string]$OutputDir = "dist",
    [string]$Version = "dev",
    [string]$Generator = "Ninja",
    [string]$Config = "Release",
    [switch]$SkipBuild
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
if (-not [System.IO.Path]::IsPathRooted($BuildDir)) {
    $BuildDir = Join-Path $RepoRoot $BuildDir
}
if (-not [System.IO.Path]::IsPathRooted($OutputDir)) {
    $OutputDir = Join-Path $RepoRoot $OutputDir
}

if (-not $SkipBuild) {
    cmake -S $RepoRoot -B $BuildDir -G $Generator `
        -DBUILD_BACKEND=OFF `
        -DBUILD_GUI=ON `
        -DBUILD_GUI_TESTS=OFF `
        "-DCMAKE_BUILD_TYPE=$Config"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    cmake --build $BuildDir --config $Config --parallel
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

$StageDir = Join-Path $BuildDir "stage-install"
if (Test-Path $StageDir) {
    Remove-Item $StageDir -Recurse -Force
}

cmake --install $BuildDir --config $Config --prefix $StageDir
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$ExeSource = Join-Path $StageDir "bin\SmartHomeGui.exe"
if (-not (Test-Path $ExeSource)) {
    throw "Installed executable not found at $ExeSource"
}

$PackageDir = Join-Path $OutputDir "SmartHomeGui"
if (Test-Path $PackageDir) {
    Remove-Item $PackageDir -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $PackageDir | Out-Null

$PackageExe = Join-Path $PackageDir "SmartHomeGui.exe"
Copy-Item $ExeSource $PackageExe -Force

$WinDeployQt = Get-Command "windeployqt6.exe" -ErrorAction SilentlyContinue
if (-not $WinDeployQt) {
    $WinDeployQt = Get-Command "windeployqt.exe" -ErrorAction SilentlyContinue
}
if (-not $WinDeployQt) {
    throw "Neither windeployqt6.exe nor windeployqt.exe was found on PATH."
}

& $WinDeployQt.Source --release --compiler-runtime $PackageExe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$ObjdumpCmd = Get-Command "objdump.exe" -ErrorAction SilentlyContinue
$GxxCmd = Get-Command "g++.exe" -ErrorAction SilentlyContinue
$NeedsMingwRuntime = $false
if ($ObjdumpCmd) {
    $Imports = & $ObjdumpCmd.Source -p $PackageExe 2>$null | Out-String
    if ($Imports -match "libstdc\+\+-6\.dll|libgcc_s_seh-1\.dll") {
        $NeedsMingwRuntime = $true
    }
} elseif ($GxxCmd) {
    $NeedsMingwRuntime = $true
}

if ($NeedsMingwRuntime) {
    $SearchDirs = @()
    if ($GxxCmd) { $SearchDirs += (Split-Path -Parent $GxxCmd.Source) }
    $SearchDirs += (Split-Path -Parent $WinDeployQt.Source)
    $SearchDirs = $SearchDirs | Select-Object -Unique

    foreach ($Dll in @("libgcc_s_seh-1.dll", "libstdc++-6.dll", "libwinpthread-1.dll")) {
        $TargetDll = Join-Path $PackageDir $Dll
        if (-not (Test-Path $TargetDll)) {
            foreach ($Dir in $SearchDirs) {
                $Candidate = Join-Path $Dir $Dll
                if (Test-Path $Candidate) {
                    Copy-Item $Candidate $TargetDll -Force
                    break
                }
            }
        }
    }
}

New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
$ZipPath = Join-Path $OutputDir "SmartHomeGui-$Version-windows-x64.zip"
if (Test-Path $ZipPath) {
    Remove-Item $ZipPath -Force
}
Compress-Archive -Path $PackageDir -DestinationPath $ZipPath -Force

if (Test-Path $StageDir) {
    Remove-Item $StageDir -Recurse -Force
}

$SizeMb = [Math]::Round(((Get-Item $ZipPath).Length / 1MB), 2)
Write-Output "Created Windows portable package: $ZipPath ($SizeMb MB)"
