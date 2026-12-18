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

$IsDebugConfig = $Config -match "(?i)^Debug$"
$DeployModeFlag = if ($IsDebugConfig) { "--debug" } else { "--release" }

# Detect toolchain compiler from CMakeCache.txt first, falling back to PE import inspection.
$CompilerFamily = $null
$CachePath = Join-Path $BuildDir "CMakeCache.txt"
if (Test-Path $CachePath) {
    $Match = Select-String -Path $CachePath -Pattern "^CMAKE_CXX_COMPILER_ID:STRING=(.+)$" | Select-Object -First 1
    if ($Match) {
        $CompilerId = $Match.Matches[0].Groups[1].Value.Trim()
        if ($CompilerId -eq "MSVC") {
            $CompilerFamily = "MSVC"
        } elseif ($CompilerId -match "^(GNU|Clang)$") {
            $CompilerFamily = "MinGW"
        }
    }
}

$ObjdumpCmd = Get-Command "objdump.exe" -ErrorAction SilentlyContinue
$DumpbinCmd = Get-Command "dumpbin.exe" -ErrorAction SilentlyContinue
if (-not $CompilerFamily) {
    if ($ObjdumpCmd) {
        $Imports = & $ObjdumpCmd.Source -p $PackageExe 2>$null | Out-String
        if ($Imports -match "libstdc\+\+-6\.dll|libgcc_s_seh-1\.dll") {
            $CompilerFamily = "MinGW"
        } elseif ($Imports -match "VCRUNTIME140|MSVCP140") {
            $CompilerFamily = "MSVC"
        }
    }
}
if (-not $CompilerFamily -and $DumpbinCmd) {
    $Imports = & $DumpbinCmd.Source /dependents $PackageExe 2>$null | Out-String
    if ($Imports -match "VCRUNTIME140|MSVCP140") {
        $CompilerFamily = "MSVC"
    } elseif ($Imports -match "libstdc\+\+-6\.dll|libgcc_s_seh-1\.dll") {
        $CompilerFamily = "MinGW"
    }
}

if ($CompilerFamily -eq "MSVC") {
    # Skip vc_redist.x64.exe installer (~25 MB); copy redistributable CRT DLLs directly for portable ZIP.
    & $WinDeployQt.Source $DeployModeFlag --no-compiler-runtime $PackageExe
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $CrtSearchDirs = @()
    if ($env:VCToolsRedistDir) {
        $Subfolder = if ($IsDebugConfig) { "debug_nonredist\x64\Microsoft.VC14*.DebugCRT" } else { "x64\Microsoft.VC14*.CRT" }
        $MatchedCrtDirs = Get-ChildItem -Path (Join-Path $env:VCToolsRedistDir $Subfolder) -Directory -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending
        foreach ($Dir in $MatchedCrtDirs) {
            $CrtSearchDirs += $Dir.FullName
        }
    }
    if (-not $IsDebugConfig -and $env:SystemRoot) {
        $CrtSearchDirs += (Join-Path $env:SystemRoot "System32")
    }
    $CrtSearchDirs = $CrtSearchDirs | Select-Object -Unique

    $RequiredCrtDlls = if ($IsDebugConfig) { @("vcruntime140d.dll", "vcruntime140_1d.dll", "msvcp140d.dll") } else { @("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll") }
    $OptionalCrtDlls = if ($IsDebugConfig) { @("msvcp140_1d.dll", "msvcp140_2d.dll") } else { @("msvcp140_1.dll", "msvcp140_2.dll") }

    foreach ($Dll in ($RequiredCrtDlls + $OptionalCrtDlls)) {
        $TargetDll = Join-Path $PackageDir $Dll
        if (-not (Test-Path $TargetDll)) {
            foreach ($Dir in $CrtSearchDirs) {
                $Candidate = Join-Path $Dir $Dll
                if (Test-Path $Candidate) {
                    Copy-Item $Candidate $TargetDll -Force
                    break
                }
            }
        }
    }

    foreach ($CoreDll in @($RequiredCrtDlls[0], $RequiredCrtDlls[2])) {
        if (-not (Test-Path (Join-Path $PackageDir $CoreDll))) {
            throw "Required MSVC CRT DLL '$CoreDll' was not found for portable package."
        }
    }
} else {
    & $WinDeployQt.Source $DeployModeFlag --compiler-runtime $PackageExe
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if ($CompilerFamily -eq "MinGW") {
        $GxxCmd = Get-Command "g++.exe" -ErrorAction SilentlyContinue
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
