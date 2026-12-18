#!/usr/bin/env pwsh
#
# Infomaniak kDrive - Desktop
# Copyright (C) 2023-2026 Infomaniak Network SA
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.

# ----------------------------------------------------------------------
# This script is used to build the dependencies of the kDrive client.
# It will use conan to install the dependencies.

<#
.SYNOPSIS
    Infomaniak kDrive Desktop – build dependencies via Conan (Windows only)

.DESCRIPTION
    Usage: infomaniak-build-tools\conan\build_dependencies.ps1 [-Help] [Debug|Release|RelWithDebInfo] [-CI] [-OutputDir <path>] [-MakeRelease] [-CleanCache] [-PruneCache] [-Update]

.PARAMETER BuildType
    Build configuration: Debug (default), Release or RelWithDebInfo.

.PARAMETER Help
    Show this help message.

.PARAMETER CI
    Switch indicating that the script is running on a CI service.

.PARAMETER OutputDir
    Custom output directory for Conan installation. If not provided, defaults to ./build-windows\build in the repo root.

.PARAMETER MakeRelease
    Use the 'infomaniak_release' Conan profile.

.PARAMETER CleanCache
    Remove source, build and temporary folders after installation, without removing installed packages.

.PARAMETER PruneCache
    After a successful installation, remove cached recipes and binaries outside its dependency graph.
    This includes other projects and build configurations; use only with a dedicated Conan cache.

.PARAMETER Update
    Ask Conan to check remotes for newer versions/revisions.
    Enabled automatically with -CI, in GitHub Actions or when KDRIVE_TEST_CI_RUNNING_ON_CI=true; opt-in for local builds.
#>

param(
    [Parameter(Mandatory = $false, Position = 0, HelpMessage = "Debug, Release or RelWithDebInfo")]
    [ValidateSet("Debug", "Release", "RelWithDebInfo")]
    [string]$BuildType = "Debug",

    [Parameter(Mandatory = $false, HelpMessage = "Show help message")]
    [switch]$Help,

    [Parameter(Mandatory = $false, HelpMessage = "Indicate running on CI")]
    [switch]$CI,

    [Parameter(Mandatory = $false, HelpMessage = "Output directory for Conan installation")]
    [string]$OutputDir,

    [Parameter(Mandatory = $false, HelpMessage = "Use the 'infomaniak_release' Conan profile.")]
    [switch]$MakeRelease,

    [Parameter(Mandatory = $false, HelpMessage = "Update environment variables after installation.")]
    [switch]$UpdateEnvironment,

    [Parameter(Mandatory = $false, HelpMessage = "Clean the Conan cache after installation to save disk space.")]
    [switch]$CleanCache,

    [Parameter(Mandatory = $false, HelpMessage = "Keep only recipes and binaries used by this installation in the Conan cache.")]
    [switch]$PruneCache,

    [Parameter(Mandatory = $false, HelpMessage = "Ask Conan to check remotes for newer versions/revisions.")]
    [switch]$Update
)

function Show-Help
{
    Write-Host "Usage: $( $MyInvocation.MyCommand.Name ) [-Help] [Debug|Release|RelWithDebInfo] [-CI] [-OutputDir <path>] [-MakeRelease] [-CleanCache] [-PruneCache] [-Update]"; exit 0
}
if ($Help)
{
    Show-Help
}

$ErrorActionPreference = "Stop"

function Log
{
    Write-Host "[INFO] $( $args -join ' ' )"
}
function Err
{
    Write-Error "[ERROR] $( $args -join ' ' )"; exit 1
}

function Remove-UnusedConanPackages
{
    param([string]$GraphPath)

    $graph = Get-Content -LiteralPath $GraphPath -Raw | ConvertFrom-Json
    $nodes = @($graph.graph.nodes.PSObject.Properties.Value | Where-Object { $_.ref -and $_.recipe -ne "Consumer" })
    if ($nodes.Count -eq 0)
    {
        Err "Cannot prune Conan cache: the installation graph contains no dependency recipes."
    }

    $recipesToKeep = @{}
    $packagesToKeep = @{}
    foreach ($node in $nodes)
    {
        if ($node.ref -notmatch '^[^#]+#[^#]+$')
        {
            Err "Cannot prune Conan cache: a dependency has no exact recipe revision."
        }
        $recipesToKeep[$node.ref] = $true
        if ($node.package_id)
        {
            $packageRef = "$($node.ref):$($node.package_id)"
            if ($node.prev)
            {
                $packagesToKeep["$packageRef#$($node.prev)"] = $true
            }
            else
            {
                # Skipped dependencies can lack a resolved binary revision.
                $packagesToKeep[$packageRef] = $true
            }
        }
        else
        {
            Err "Cannot prune Conan cache: a dependency has no package ID."
        }
    }

    $cacheJson = & $ConanExe list "*#*:*#*" --format=json
    if ($LASTEXITCODE -ne 0)
    {
        Err "Failed to list Conan cache before pruning."
    }
    $cache = ($cacheJson -join "`n") | ConvertFrom-Json
    if (-not $cache.PSObject.Properties["Local Cache"])
    {
        Err "Cannot prune Conan cache: the cache listing is missing."
    }

    $referencesToRemove = @(
        foreach ($recipe in $cache.'Local Cache'.PSObject.Properties)
        {
            foreach ($revision in $recipe.Value.revisions.PSObject.Properties)
            {
                $recipeRef = "$($recipe.Name)#$($revision.Name)"
                if (-not $recipesToKeep.ContainsKey($recipeRef))
                {
                    $recipeRef
                    continue
                }
                foreach ($package in $revision.Value.packages.PSObject.Properties)
                {
                    $packageRef = "${recipeRef}:$($package.Name)"
                    foreach ($binary in $package.Value.revisions.PSObject.Properties)
                    {
                        $binaryRef = "$packageRef#$($binary.Name)"
                        if (-not $packagesToKeep.ContainsKey($packageRef) -and -not $packagesToKeep.ContainsKey($binaryRef))
                        {
                            $binaryRef
                        }
                    }
                }
            }
        }
    )

    foreach ($reference in $referencesToRemove)
    {
        Log "Removing unused Conan cache artifact: $reference"
        & $ConanExe remove $reference --confirm
        if ($LASTEXITCODE -ne 0)
        {
            Err "Failed to remove Conan cache artifact '$reference'."
        }
    }
    Log "Conan cache pruned."
}

# Determine repository root and default output directory
$CurrentDir = (Get-Location).Path
$DefaultOutputDir = Join-Path $CurrentDir "build-windows"

# If a custom output directory is provided, use it
if ($OutputDir)
{
    Log "Using custom output directory: $OutputDir"
}
else
{
    $OutputDir = $DefaultOutputDir
    Log "No custom output directory provided. Using default: $OutputDir"
}

# Remove previous CMakeUserPresets.json if it exists
if (Test-Path -Path ".\CMakeUserPresets.json")
{
    Log "Removing previous CMakeUserPresets.json file."
    Remove-Item -Path ".\CMakeUserPresets.json" -Force
}



function Get-ConanExePath
{
    try
    {
        $cmd = Get-Command conan.exe -ErrorAction Stop
        Log "Conan executable found at: $( $cmd.Path )"
        return $cmd.Path
    }
    catch
    {
    }

    try
    {
        $pythonCmd = Get-Command python -ErrorAction Stop

        $venvCheck = & $pythonCmd -c 'import sys; print(sys.prefix != sys.base_prefix)'
        if ($venvCheck.Trim().ToLower() -ne "true")
        {
            Write-Warning "Python virtual environment not activated. It is recommended to install conan with a virtual env."
        }
    }
    catch
    {
        Err "Interpreter 'python' not found. Please install Python 3 and/or add it to the PATH."
        return $null
    }

    $pythonCode = @"
import os, sys
try:
    import conans
except ImportError:
    sys.exit(1)
modpath = conans.__file__
prefix = modpath.split(os.sep + 'Lib' + os.sep)[0]
exe = os.path.join(prefix, 'Scripts', 'conan.exe')
print(exe)
"@

    $rawPath = & $pythonCmd.Path -c $pythonCode 2> $null
    $exePath = $rawPath.Trim()
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $exePath))
    {
        Err "Unable to locate 'conan.exe' via Python."
        return $null
    }

    Log "Conan executable found at: $exePath"
    return $exePath
}

# If we are running in CI mode, we activate the python virtual environment.
if ($CI)
{
    $env:KDRIVE_TEST_CI_RUNNING_ON_CI = "true"
    # Activate the python virtual environment.
    & "C:\Program Files\Python313\.venv\Scripts\activate.ps1"

    # Call Launch-VsDevShell.ps1 to set up the environment for MSVC
    & "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1" `
            -Arch amd64 `
            -HostArch amd64 `
            -SkipAutomaticLocation
    Log "CI mode enabled."
    $env:SSL_CERT_FILE = (& python -m certifi).Trim() # Because of the CI User on Windows, we need to set the SSL_CERT_FILE environment variable to the certifi bundle.
    Log "SSL_CERT_FILE set to $( $env:SSL_CERT_FILE )"
}

# Locate Conan executable
$ConanExe = Get-ConanExePath
if (-not $ConanExe)
{
    Err "Conan executable not found. Please ensure Conan is installed and accessible."
}

function Has-Profile
{
    param(
        [string]$ProfileName
    )
    $profiles = & $ConanExe profile list
    return $profiles -match "^\s*$ProfileName\s*$"
}


if (-not (Test-Path -Path "infomaniak-build-tools/conan" -PathType Container))
{
    Err "Please run this script from the repository root."
}

$ConanRemoteBaseFolder = Join-Path $CurrentDir "infomaniak-build-tools/conan"
$LocalRemoteName = "localrecipes"

Log "Current conan home configuration:"
& $ConanExe config home

if ($MakeRelease)
{
    $ConanProfile = "infomaniak_release"
    if (-not (Has-Profile -ProfileName $ConanProfile))
    {
        Err "Profile '$ConanProfile' does not exist. Please create it."
    }
    $profilePath = & $ConanExe profile path $ConanProfile
    if (-not (Get-Content $profilePath | Select-String -Pattern 'build_type=(Release|RelWithDebInfo)'))
    {
        Err "Profile '$ConanProfile' must set build_type to Release or RelWithDebInfo."
    }
    if (Get-Content $profilePath | Select-String -Pattern 'tools.cmake.cmaketoolchain:user_toolchain')
    {
        Err "Profile '$ConanProfile' must not set tools.cmake.cmaketoolchain:user_toolchain."
    }
    Log "Using '$ConanProfile' profile for Conan."
}
else
{
    $ConanProfile = "default"
    Log "Using '$ConanProfile' profile for Conan."
}

# Define a Conan "Remote" pointing at the on-disk recipe folder.
# The remote is re-registered on every run: this clears any stale state (package
# filters, URL, enabled flag) left behind by a previous setup on persistent machines.
Log "Registering Conan remote '$LocalRemoteName' at '$ConanRemoteBaseFolder'."
# Windows PowerShell turns native stderr into a terminating error when
# '$ErrorActionPreference' is 'Stop', so tolerate a missing remote explicitly.
$ErrorActionPreference = "Continue"
& $ConanExe remote remove $LocalRemoteName 2> $null
$ErrorActionPreference = "Stop"
& $ConanExe remote add $LocalRemoteName $ConanRemoteBaseFolder
if ($LASTEXITCODE -ne 0)
{
    Err "Failed to add local Conan remote."
}

# Ensure output directory exists
New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null # mkdir

Log "Installing Conan dependencies..."
$conanInstallArgs = @(
    "install", ".",
    "--output-folder=$OutputDir",
    "--build=missing",
    "-s:a=build_type=$BuildType",
    "--profile:all=$ConanProfile",
    "-r", $LocalRemoteName,
    "-r", "conancenter",
    "-c", "tools.cmake.cmaketoolchain:generator=Ninja",
    "-c", "tools.env.virtualenv:powershell=powershell"
)
$enableUpdate = $Update -or $CI -or $env:GITHUB_ACTIONS -eq "true" -or $env:KDRIVE_TEST_CI_RUNNING_ON_CI -eq "true"
Log "Conan update enabled: $enableUpdate"
if ($enableUpdate)
{
    $conanInstallArgs += "--update"
}
if ($PruneCache)
{
    $conanGraphPath = Join-Path $OutputDir "conan-install-graph.json"
    $conanInstallArgs += @("--format=json", "--out-file=$conanGraphPath")
}
& $ConanExe @conanInstallArgs
if ($LASTEXITCODE -ne 0)
{
    Err "Failed to install Conan dependencies."
}

Log "Conan dependencies successfully installed in: $OutputDir"

if ($PruneCache)
{
    Log "Pruning Conan cache to keep only this installation's dependencies..."
    Remove-UnusedConanPackages -GraphPath $conanGraphPath
}

#clear old conan PATH entries
Log "Removing previous conan path in user Path environment variable..."
$currentUserPath = [System.Environment]::GetEnvironmentVariable("Path", "User")
$newUserPath = ($currentUserPath -split ';' | Where-Object { $_ -notlike "*\.conan2\*" }) -join ';'
[System.Environment]::SetEnvironmentVariable("Path", $newUserPath, "User")
Log "previous conan path entries removed."

if ($CleanCache)
{
    Log "Cleaning Conan cache to save disk space..."
    & $ConanExe cache clean --source --build --temp "*"
    if ($LASTEXITCODE -ne 0)
    {
        Err "Failed to clean Conan cache."
    }
    Log "Conan cache cleaned."
}

# Update user environment variables if requested (programs will need to be restarted to see the changes)
if ($UpdateEnvironment)
{
    Log "Adding new conan path to user Path environment variable..."
    $currentUserPath = [System.Environment]::GetEnvironmentVariable("Path", "User")

    $conanRoot = Join-Path $env:USERPROFILE ".conan2\p"
    function Get-ConanBinaries {
    param(
        [string]$Path,

        [string[]]$ExcludedFolderPatterns = @(
            "^straw.*",
            "qml",
            "plugins",
            "external"
        )
    )

    foreach ($item in Get-ChildItem -Path $Path -Force) {

        if (-not $item.PSIsContainer) {
            continue
        }

        # Skip excluded folders using regex patterns
        $isExcluded = $false

        foreach ($pattern in $ExcludedFolderPatterns) {
            if ($item.Name -match $pattern) {
                Log "Skipping excluded folder: $($item.FullName)"
                $isExcluded = $true
                break
            }
        }

        if ($isExcluded) {
            continue
        }

        # Skip unwanted Conan cache subtree early
        if ($item.FullName -match '\\.conan2\\p\\b\\[^\\]+\\b') {
            Log "Skipping Conan cache subtree: $($item.FullName)"
            continue
        }

        # Register folders containing DLLs
        if (Get-ChildItem -Path $item.FullName -Filter "*.dll" -File -ErrorAction SilentlyContinue) {
            Log "Registering bin directory: '$($item.FullName)'"
            $item.FullName
        }
        else {
            Get-ConanBinaries -Path $item.FullName -ExcludedFolderPatterns $ExcludedFolderPatterns
        }
    }
}

    Log "Starting Conan binary scan from root: $conanRoot"

    $conanBinPaths = Get-ConanBinaries $conanRoot | Sort-Object -Unique

    Log "Completed Conan scan. Found $($conanBinPaths.Count) unique binary directories."

    foreach ($path in $conanBinPaths)
    {
        if (-not ($newUserPath -split ';' | Where-Object { $_ -eq $path }))
        {
            Log "Adding '$path' to user Path."
            $newUserPath += ";$path"
        }
    }
    [System.Environment]::SetEnvironmentVariable("Path", $newUserPath, "User")
    Log "New user Path set to: $newUserPath"
    Log "User Path environment variable updated. Please restart your programs to apply the changes."
}

if ($CI)
{
    # Exit the python virtual environment.
    deactivate
}
