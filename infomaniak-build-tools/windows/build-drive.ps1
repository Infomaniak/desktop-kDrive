<#
 Infomaniak kDrive - Desktop App
 Copyright (C) 2023-2026 Infomaniak Network SA

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <http://www.gnu.org/licenses/>.
#>

# Parameters :
Param(
    # BuildType	: The type of build (Debug will run the tests, Release will sign the app)
    [ValidateSet('Release', 'RelWithDebInfo', 'Debug')]
    [string] $buildType = "RelWithDebInfo",

    # Thumbprint: The thumbprint of the debug or KSP certificate
    [string] $thumbprint,

    # RepositoryRootPath: The path to the root of the repository
    [string] $repositoryRootPath = $PWD.Path,

    # Clean: The files to clean on execution
    [string] $clean,

    # Ext: Rebuild the extension (automatically done if vfs.h is missing)
    [switch] $ext,

    # Ci: Build configured for CI
    [switch] $ci,

    # Msi: Build MSI installer
    [switch] $msi,

    # Coverage: Flag to enable or disable the code coverage computation
    [switch] $coverage,

    # Unit tests: Flag to enable or disable the build of unit tests
    [switch] $unitTests,

    # Build only the Windows GUI, without the server or packaging
    [switch] $guiOnly,

    # include new GUI: Flag to enable or disable the new GUI build. If included, any user in the internal release channel will be able to test it. 
    # The legacy GUI will still be built and installed alongside and can be launched by clicking on kDrive logo on the top left corner of the new GUI.
    [bool] $newGui,

    # Help: Displays the help message and exits
    [switch] $help
)

if ($guiOnly -and -not $help) {
    if ($ext -or $msi -or $coverage -or $unitTests -or $clean) {
        throw "-guiOnly cannot be combined with -ext, -msi, -coverage, -unitTests or -clean."
    }

    $ErrorActionPreference = "Stop"
    $clientPath = Join-Path $repositoryRootPath "src/gui4/windows/kDrive client"
    $clientProject = Join-Path $clientPath "kDrive client/kDrive client.csproj"
    $bootstrapperProject = Join-Path $clientPath "Bootstrapper/Bootstrapper.csproj"

    function Invoke-Dotnet {
        & dotnet @args
        if ($LASTEXITCODE -ne 0) {
            exit $LASTEXITCODE
        }
    }

    Push-Location $clientPath
    try {
        Invoke-Dotnet tool restore
        Invoke-Dotnet restore $clientProject -p:Platform=x64
        Invoke-Dotnet build $bootstrapperProject
        Invoke-Dotnet build $clientProject -c $buildType -r win-x64 -p:Platform=x64 --self-contained true
    } finally {
        Pop-Location
    }
    exit 0
}

#################################################################################################
#                                                                                               #
#                                       PATHS AND VARIABLES                                     #
#                                                                                               #
#################################################################################################

# CMake will treat any backslash as escape character and return an error
$repositoryRootPath = $repositoryRootPath.Replace('\', '/')
$contentPath = "$repositoryRootPath/build-windows"
$buildPath = "$contentPath/build"
$installPath = "$contentPath/install"

$extPath = "$repositoryRootPath/extensions/windows/cfapi"
$clientPath = "$repositoryRootPath/src/gui4/windows/kDrive client"
$vfsDir = "$extPath/x64/Release"

# Files to be added to the archive and then packaged
$archivePath = "$installPath/bin"
$archiveName = "kDrive.7z"

# NSIS needs the path to use backslash
$archiveDataPath = ('{0}\build-windows\{1}' -f $repositoryRootPath.Replace('/', '\'), $archiveName)

$measureSignatureUsageScript = "$repositoryRootPath/infomaniak-build-tools/windows/Measure-SignatureUsage.ps1"

#################################################################################################
#                                                                                               #
#                                            IMPORT                                             #
#                                                                                               #
#################################################################################################
. "$repositoryRootPath\infomaniak-build-tools\version-helpers.ps1"

#################################################################################################
#                                                                                               #
#                                           FUNCTIONS                                           #
#                                                                                               #
#################################################################################################

function Set-Bullseye-Coverage {
    param (
        [bool] $enabled
    )

    $cov01Parameter ="-0"
    if ($enabled) {
        $cov01Parameter = "-1"
        # Without the next line, CMake may not wrap the compiler.
        $env:Path="$env:Programfiles\BullseyeCoverage\bin;$env:Path"
    }

    try {
        $cmd = Get-Command cov01.exe -ErrorAction Stop
        & $cmd $cov01Parameter
     } catch {
        Write-Host "BullseyeCoverage cov01.exe command not found."
        return 1
     }
     
     $outputString = "disabled"
     if ($enabled) {
        $outputString = "enabled"
    }

     Write-Host "BullseyeCoverage is $outputString."
     return 0
}

function Clean {
    param (
        [string] $cleanPath
    )

    if (Test-Path -Path $cleanPath) {
        Remove-Item -Path $cleanPath -Recurse
    }
}

function Get-Version {
    param(
        [Parameter(Mandatory = $false)]
        [bool]$IncludeBuildVersion = $true
    )
    Get-VersionFromJson -RepositoryRootPath $repositoryRootPath -IncludeBuildVersion $IncludeBuildVersion
    
}

function Get-Cert-Property {
    param (
        [string] $thumbprint,
        [bool] $ci, # On CI build machines, the certificate are located in local computer store
        [string] $property
    )
    $certStore = "Cert:\CurrentUser\My"
    $value = Get-ChildItem $certStore/$thumbprint | Select -ExpandProperty $property

    return $value
}

function Get-Subject {
    param (
        [string] $thumbprint,
        [bool] $ci # On CI build machines, the certificate are located in local computer store
    )

    $subject = Get-Cert-Property $thumbprint $ci "Subject"
    return $subject
}

function Get-Publisher-Hash {
    param (
        [string] $publisherName
    )

    $publisherNameAsUnicode = [System.Text.Encoding]::Unicode.GetBytes($publisherName);
    $publisherSha256 = [System.Security.Cryptography.HashAlgorithm]::Create("SHA256").ComputeHash($publisherNameAsUnicode);
    $publisherSha256First8Bytes = $publisherSha256 | Select-Object -First 8;
    $publisherSha256AsBinary = $publisherSha256First8Bytes | ForEach-Object { [System.Convert]::ToString($_, 2).PadLeft(8, '0') };
    $asBinaryStringWithPadding = [System.String]::Concat($publisherSha256AsBinary).PadRight(65, '0');

    $encodingTable = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

    $result = "";
    for ($i = 0; $i -lt $asBinaryStringWithPadding.Length; $i += 5)
    {
        $asIndex = [System.Convert]::ToInt32($asBinaryStringWithPadding.Substring($i, 5), 2);
        $result += $encodingTable[$asIndex];
    }

    return $result.ToLower();
}

function Get-Aumid {
    param (
        [string] $thumbprint,
        [bool] $ci
    )

    # Get the certificate subject (publisher)
    $subject = Get-Subject -Thumbprint $thumbprint -Ci $ci

    if (!$subject) {
        Write-Host "The certificate subject could not be retrieved.
                   Exiting." -f Red
        exit 1
    }

    Write-Host "Certificate subject: $subject"

    # Compute the publisher hash (AUMID suffix) from the full subject DN
    $aumid = Get-Publisher-Hash -PublisherName $subject

    Write-Host "Computed AUMID: $aumid"

    return $aumid
}

function Get-Package-Name {
    param (
        [switch] $msi,
	[switch] $exe
    )

    $prodName = "kDrive"
    $version = Get-Version -IncludeBuildVersion $true
	if ($msi) {
		$appName = "$prodName-$version.msi"
	} ElseIf ($exe) {
		$appName = "$prodName-$version.exe"
	} else {
		$appName = "$prodName-$version"
	}

    return $appName
}

function Get-Installer-Path {
    param (
        [string] $contentPath,
		[switch] $msi
    )

	if ($msi) {
		$appName = Get-Package-Name -msi
	} else {
		$appName = Get-Package-Name -exe
	}
    
    $installerPath = "$contentPath/$appName"

    return $installerPath
}

function Build-Extension {
    param (
        [string] $repositoryRootPath,
        [string] $contentPath,
        [string] $extPath,
        [string] $buildType,
        [string] $thumbprint
    )

    Write-Host "Building extension ($buildType) ..."

    $configuration = $buildType
    if ($buildType -eq "RelWithDebInfo") { $configuration = "Release" }

    $subject = Get-Subject -Thumbprint $thumbprint -Ci $ci
    Write-Host "Subject: $subject for thumbprint $thumbprint"

    $appxManifestPath = "$extPath\FileExplorerExtensionPackage\Package.appxmanifest"
    if (Test-Path $appxManifestPath) {
        (Get-Content $appxManifestPath -Raw) -replace 'Publisher="[^"]*"', "Publisher=`"$subject`"" |
        Set-Content -Encoding UTF8 -Force $appxManifestPath
    } else {
        Write-Host "Package.appxmanifest not found at $appxManifestPath" -ForegroundColor Red
        exit 1
    }

    $version = Get-version -IncludeBuildVersion $true
    Write-Host "Extension version: $version"

    $aumid = Get-Aumid -Thumbprint $thumbprint -Ci $ci
    Write-Host "Building extension with AUMID: $aumid"

    msbuild "$extPath\kDriveExt.sln" /t:Restore /p:RestorePackagesConfig=true
    msbuild "$extPath\kDriveExt.sln" /p:Configuration=$configuration /p:Platform=x64 /p:PublishDir="$extPath\FileExplorerExtensionPackage\AppPackages\" /p:DeployOnBuild=true /p:KDC_DEBUG_AUMID="$aumid" /p:KDC_RELEASE_AUMID="$aumid" /p:KDC_SIGNING_THUMBPRINT="$thumbprint"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $bundlePath = "$extPath/FileExplorerExtensionPackage/AppPackages/FileExplorerExtensionPackage_${version}_Test/FileExplorerExtensionPackage_${version}_x64_arm64.msixbundle"
    # The bundle is already signed by msbuild (without timestamp): force re-signing to add the timestamp.
    Sign-File -FilePath $bundlePath -Upload $upload -Thumbprint $thumbprint -Description "FileExplorerExtensionPackage" -Force

    $srcVfsPath = "$repositoryRootPath/src/libcommonserver/vfs/win/."
    Copy-Item -Path "$extPath/Vfs/../Common/debug.h" -Destination $srcVfsPath
    Copy-Item -Path "$extPath/Vfs/Vfs.h" -Destination $srcVfsPath

    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    # Create a copy for NSIS.template.nsi.in where paths are shorter (long paths can cause the NSIS `File` function to fail).
    Copy-Item -Path "$extPath/FileExplorerExtensionPackage/AppPackages/FileExplorerExtensionPackage_${version}_Test" -Destination "$contentPath/vfs_appx_directory" -Recurse

    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "Extension built."
}

function CMake-Build-And-Install {
    param (
        [string] $repositoryRootPath,
        [string] $installPath,
        [string] $vfsDir,
        [bool] $ci,
        [bool] $newGui
    )
    Write-Host "1) Installing Conan dependencies…"
    $conanFolder = Join-Path $buildPath "conan"
    # mkdir -p this folder
    if (-not (Test-Path $conanFolder)) {
        New-Item -Path $conanFolder -ItemType Directory
    }
    Write-Host "Conan folder: $conanFolder"

    if ($ci) {
      & "$repositoryRootPath\infomaniak-build-tools\conan\build_dependencies.ps1" Release -OutputDir $conanFolder -Ci -MakeRelease -CleanCache -Update
    } else {
      & "$repositoryRootPath\infomaniak-build-tools\conan\build_dependencies.ps1" Release -OutputDir $conanFolder -MakeRelease -CleanCache
    }

    
    $conanToolchainFile = Get-ChildItem -Path $conanFolder -Filter "conan_toolchain.cmake" -Recurse -File |
            Select-Object -ExpandProperty FullName -First 1

    if (-not (Test-Path $conanToolchainFile)) {
        Write-Error "Conan toolchain file not found. Abort."
        exit 1
    }

    $conanGeneratorsFolder = Split-Path -Parent $conanToolchainFile
    $env:QTDIR = (& "$repositoryRootPath\infomaniak-build-tools\conan\find_conan_dep.ps1" -Package "qt" -BuildDir "$conanGeneratorsFolder") -replace '\\bin$', ''
    if (-not $env:QTDIR -or -not (Test-Path $env:QTDIR)) {
        Write-Error "Qt not found in Conan dependencies. Abort."
        exit 1
    }

    Write-Host "Conan toolchain file used: $conanToolchainFile"

    Write-Host "2) Configuring and building with CMake ..."

    $compiler = "cl.exe"

    $args = @("'-GNinja'")
    $args += ("'-DCMAKE_BUILD_TYPE=$buildType'")
    $args += ("'-DCMAKE_INSTALL_PREFIX=$installPath'")
    $args += ("'-DCMAKE_PREFIX_PATH=$installPath'")

    if ($ci) {
        $args += ("'-DCMAKE_EXPORT_COMPILE_COMMANDS=ON'")
    }

    $flags = @(
        "'-DCMAKE_TOOLCHAIN_FILE=$conanToolchainFile'",
        "'-DCMAKE_EXPORT_COMPILE_COMMANDS=1'",
        "'-DCMAKE_MAKE_PROGRAM=ninja.exe'",
        "'-DQT_QMAKE_EXECUTABLE:STRING=cmake.exe'",
        "'-DCMAKE_C_COMPILER:STRING=$compiler'",
        "'-DCMAKE_CXX_COMPILER:STRING=$compiler'",
        "'-DBIN_INSTALL_DIR:PATH=$repositoryRootPath'",
        "'-DVFS_DIRECTORY:PATH=$vfsDir'",
        "'-DKDRIVE_THEME_DIR:STRING=$repositoryRootPath/infomaniak'",
        "'-DPLUGINDIR:STRING=C:/Program Files (x86)/kDrive/lib/kDrive/plugins'",
        "'-DZLIB_INCLUDE_DIR:PATH=C:/Program Files (x86)/zlib-1.2.11/include'",
        "'-DAPPLICATION_NAME:STRING=kDrive'"
    )

    if ($unitTests) {
        $flags += ("'-DBUILD_UNIT_TESTS:BOOL=TRUE'")
    }

    if ($coverage) {
        $flags += ("'-DKD_COVERAGE:BOOL=TRUE'")
    }

    if($newGui) {
        $flags += ("'-DBUILD_GUI:BOOL=TRUE'")
        $flags += ("'-DBUILD_GUI_LEGACY:BOOL=FALSE'")
    } else {
        $flags += ("'-DBUILD_GUI:BOOL=FALSE'")
        $flags += ("'-DBUILD_GUI_LEGACY:BOOL=TRUE'")
    } 

    $args += $flags

    $args += ("'-B$buildPath'")
    $args += ("'-H$repositoryRootPath'")

    & "$conanGeneratorsFolder/conanbuild.ps1" # Ensure the cmake used is the one from conan.

    $cmake = ('cmake.exe {0}' -f ($args -Join ' '))

    Write-Host $cmake
    Invoke-Expression $cmake

    $buildArgs += @('--build', $buildPath, '--target all install')
    $buildCall = ('cmake.exe {0}' -f ($buildArgs -Join ' '))

    Write-Host "Building and installing executables with CMake ..."

    Write-Host $buildCall
    Invoke-Expression $buildCall

    Write-Host "CMake build done."
    & "$conanGeneratorsFolder/deactivate_conanbuild.ps1" # Ensure the cmake used is the one from conan.
    & "$conanGeneratorsFolder/conanrun.ps1" # Ensure the cmake used is the one from conan.
}

function Get-Icon-Path {
    param (
        [string] $buildPath,
        [bool] $newGui
    )

    # NSIS needs the path to use backslash
    if(-not $newGui) {
        $iconPath = "$buildPath\src\gui\kdrive-win.ico".Replace('/', '\')
    } else {
        $iconPath = "$buildPath\bin\client\Assets\kdrive.ico".Replace('/', '\')
    }

    return $iconPath
}

function Set-Up-NSIS {
    param (
        [string] $buildPath,
        [string] $contentPath,
        [string] $extPath,
        [string] $vfsDir,
        [string] $archiveName,
        [string] $archivePath,
        [string] $archiveDataPath,
        [string] $thumbprint,
        [bool] $ci,
        [bool] $newGui
    )

    Write-Host "Setting up NSIS."

    # NSIS needs the path to use backslash
    $iconPath = Get-Icon-Path -buildPath $buildPath -newGui $newGui
    $appName = Get-Package-Name -exe
   
    $installerPath = Get-Installer-Path -ContentPath $contentPath

    Write-Host "NSIS installer path: '$installerPath'."

    Clean $installerPath

    $aumid = Get-Aumid -Thumbprint $thumbprint -Ci $ci
    $prodName = "kDrive"
    $compName = "Infomaniak Network SA"
    $version = Get-Version -IncludeBuildVersion $true

    $scriptContent = Get-Content "$buildPath/NSIS.template.nsi" -Raw
    $scriptContent = $scriptContent -replace "@{icon}", $iconPath
    $scriptContent = $scriptContent -replace "@{vfs_appx_directory}", "$contentPath\vfs_appx_directory"
    $scriptContent = $scriptContent -replace "@{installerIcon}", "!define MUI_ICON $iconPath"
    $scriptContent = $scriptContent -replace "@{company}", $compName
    $scriptContent = $scriptContent -replace "@{productname}", $prodName
    $scriptContent = $scriptContent -replace "@{nsis_include_internal}", '!addincludedir "C:\Program Files (x86)\NSIS"'
    $scriptContent = $scriptContent -replace "@{nsis_include}", "!addincludedir $buildPath"
    $scriptContent = $scriptContent -replace "@{dataPath}", $archiveDataPath
    $scriptContent = $scriptContent -replace "@{dataName}", $archiveName
    $scriptContent = $scriptContent -replace "@{setupname}", "$appName"
    $scriptContent = $scriptContent -replace "@{7za}", $7ZaPath
    $scriptContent = $scriptContent -replace "@{version}", $version
    $scriptContent = $scriptContent -replace "@{AUMID}", $aumid
    Set-Content -Path "$buildPath/NSIS.template.nsi" -Value $scriptContent

    Write-Host "NSIS is set up."
}

function Sign-File {
    param (
        [string] $filePath,
        [string] $thumbprint,
        [string] $description = "",
        [switch] $force
    )

    if (-not $force) {
        $signature = Get-AuthenticodeSignature -FilePath $filePath
        if ($signature.Status -eq 'Valid') {
            Write-Host "Skipping $filePath, already signed by $($signature.SignerCertificate.Subject)"
            return
        }
    }

    Write-Host "Signing the file $filePath with thumbprint $thumbprint"
    & signtool.exe sign /sha1 $thumbprint /tr http://timestamp.digicert.com?td=sha256 /fd sha256 /td sha256 /v /debug /d $description $filePath
    $res = $LASTEXITCODE
    Write-Host "Signing exit code: $res" -ForegroundColor Yellow
    if ($res -ne 0) {
        Write-Host "Signing failed with exit code $res" -ForegroundColor Red
        exit $res
    }
    else {
        Write-Host "Signing successful." -ForegroundColor Green
    }
}

function Prepare-Archive {
    param (
        [string] $buildType,
        [string] $buildPath,
        [string] $vfsDir,
        [bool] $newGui,
        [string] $newGuiDir,
        [string] $archivePath,
        [bool] $ci,
        [string] $thumbprint
    )

    Write-Host "Preparing the archive ..."

    $dependencies = @(
        "${env:ProgramFiles(x86)}/zlib-1.2.11/bin/zlib1",
        "${env:ProgramFiles(x86)}/libzip/bin/zip",
        "$vfsDir/Vfs",
        "$buildPath/bin/kDrive_vfs_win"
    )

    Write-Host "Copying dependencies to the folder $archivePath"
    foreach ($file in $dependencies) {
        if (($buildType -eq "Debug") -and (Test-Path -Path "${file}d.dll")) {
            $dllPath = "${file}d.dll"
        } else {
            $dllPath = "$file.dll"
        }

        Copy-Item -Path "$dllPath" -Destination "$archivePath"
    }

    $find_dep_script = "$repositoryRootPath/infomaniak-build-tools/conan/find_conan_dep.ps1"
    $packages = @( # Qt dependencies are handled by windeployqt
        @{ Name = "xxhash";    Dlls = @("xxhash") },
        @{ Name = "log4cplus"; Dlls = @("log4cplus") },
        @{ Name = "openssl";   Dlls = @("libcrypto-3-x64", "libssl-3-x64") },
        @{ Name = "sentry";    Dlls = @("sentry") },
        @{ Name = "poco";      DLLs = @("PocoCrypto", "PocoFoundation", "PocoJSON", "PocoNet", "PocoNetSSL", "PocoUtil", "PocoXML") }
    )

    foreach ($pkg in $packages) {
        $args = @{ Package = $pkg.Name; BuildDir = $buildPath }
        $binFolder = & $find_dep_script @args
        foreach ($dll in $pkg.Dlls) {
            if (-not (Test-Path "$binFolder/$dll.dll")) {
                Write-Host "Missing DLL: $dll.dll" -ForegroundColor Red
                exit 1
            }
            Copy-Item -Path "$binFolder/$dll.dll" -Destination "$archivePath"
        }
    }

    # The translations are part of the payload shared by the NSIS and MSI installers
    if (Test-Path -Path "$installPath/i18n") {
        Copy-Item -Path "$installPath/i18n" -Destination $archivePath -Recurse -Force
    }

    Copy-Item -Path "$repositoryRootPath/sync-exclude-win.lst" -Destination "$archivePath/sync-exclude.lst"
    Copy-Item -Path "$repositoryRootPath/sync-folder-rules-win.csv" -Destination "$archivePath/sync-folder-rules.csv"

    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $iconPath = Get-Icon-Path $buildpath
    if (Test-Path -Path $iconPath) {
        Copy-Item -Path "$iconPath" -Destination $archivePath
    }

    $crashpad_folder = & $find_dep_script -BuildDir $buildPath -Package sentry

    $binaries = @(
        "$crashpad_folder/crashpad_handler.exe",
        "kDrive.exe"
    )

    if(-not $newGui) {
        $binaries += "kDrive_client.exe"
    }

    # Move each executable to the bin folder
    foreach ($file in $binaries) {
        if (Test-Path -Path $buildPath/bin/$file) {
            Copy-Item -Path "$buildPath/bin/$file" -Destination "$archivePath"
            & "$env:QTDIR\bin\windeployqt.exe" "$archivePath\$file"
        }
        else {
            Copy-Item -Path $file -Destination $archivePath
        }
    }

    Remove-Item -Path "$archivePath/client" -Recurse -Force -ErrorAction SilentlyContinue
    Write-Host "newGui is set to : $newGui"

    if ($newGui) {
        # Copy client files
        Write-Host "Copying new client files ($newGuiDir) to the archive ..."
        Copy-Item -Path "$newGuiDir/." -Destination "$archivePath/client" -Recurse -ErrorAction Stop
    }

    # Sign all the .exe and .dll files of the archive (already signed files, e.g. Qt DLLs, are skipped by Sign-File)
    $filesToSign = Get-ChildItem -Path "$archivePath" -Recurse -Include *.exe, *.dll
    foreach ($file in $filesToSign) {
        Sign-File -FilePath $file.FullName -Upload $upload -Thumbprint $thumbprint -Description $file.Name
    }

    Write-Host "Archive prepared."
}

function Create-Archive {
    param (
        [string] $repositoryRootPath,
        [string] $buildPath,
        [string] $contentPath,
        [string] $installPath,
        [string] $archiveName,
        [string] $archivePath,
        [bool] $ci,
        [string] $thumbprint
    )

    Write-Host "Creating the archive ..."

    $target = "$contentPath/$archiveName"
    $sourceFiles = "$archivePath/*"

    7za a -mx=5 $target $sourceFiles

    # Fail the build if the payload is missing files the installer relies on
    $requiredFiles = @("kDrive.exe", "sync-exclude.lst")
    if (Test-Path "$archivePath/client") { $requiredFiles += "client\Resources.pri" }
    $archiveEntries = & 7za l -ba $target
    foreach ($requiredFile in $requiredFiles) {
        if (-not ($archiveEntries | Where-Object { ($_ -split '\s+')[-1] -eq $requiredFile })) {
            Write-Error "The archive is missing the required file $requiredFile"
            exit 1
        }
    }

    Copy-Item -Path "$repositoryRootPath\cmake\modules\NSIS.InstallOptions.ini.in" -Destination "$buildPath/NSIS.InstallOptions.ini"
    Copy-Item -Path "$repositoryRootPath\cmake\modules\NSIS.InstallOptionsWithButtons.ini.in" -Destination "$buildPath/NSIS.InstallOptionsWithButtons.ini"

    & makensis "$buildPath\NSIS.template.nsi"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $appName = Get-Package-Name -exe
    Move-Item -Path "$buildPath\$appName" -Destination "$contentPath"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    # Sign final installer
    $installerPath = Get-Installer-Path -ContentPath $contentPath

    if (Test-Path -Path $installerPath) {
        Sign-File -FilePath $installerPath -Thumbprint $thumbprint -Description $appName
        Write-Host ("$installerPath signed successfully.") -f Green
    }
    else {
        Write-Host ("$installerPath not found. Unable to sign final installer.") -f Red
        exit 1
    }

    Write-Host "Archive created."
}

# Windows Installer only considers the first three version fields: Major.Minor.Build.Revision -> Major.Minor.(Build * 1000 + Revision)
function Get-Msi-Version {
    param (
        [string] $version
    )

    if ($version -notmatch '^(\d+)\.(\d+)\.(\d+)\.(\d+)$') {
        Write-Host "Unable to map the version '$version' to an MSI version: four non-negative numeric components are expected." -f Red
        exit 1
    }

    $major = [System.Numerics.BigInteger]::Parse($Matches[1])
    $minor = [System.Numerics.BigInteger]::Parse($Matches[2])
    $build = [System.Numerics.BigInteger]::Parse($Matches[3])
    $revision = [System.Numerics.BigInteger]::Parse($Matches[4])

    if ($major -gt 255 -or $minor -gt 255) {
        Write-Host "Unable to map the version '$version' to an MSI version: the major and minor components must not exceed 255." -f Red
        exit 1
    }
    if ($revision -ge 1000) {
        Write-Host "Unable to map the version '$version' to an MSI version: the revision component must be lower than 1000." -f Red
        exit 1
    }

    $msiBuild = $build * 1000 + $revision
    if ($msiBuild -gt 65535) {
        Write-Host "Unable to map the version '$version' to an MSI version: Build * 1000 + Revision must not exceed 65535." -f Red
        exit 1
    }

    return "$major.$minor.$msiBuild"
}

function Repair-Msi-FileLanguages {
    param (
        [string] $installerPath,
        [string] $productLanguage
    )

    $ErrorActionPreference = 'Stop'
    $installer = $database = $files = $languageView = $languageRecord = $file = $null
    try {
        $installer = New-Object -ComObject WindowsInstaller.Installer
        $database = $installer.OpenDatabase($installerPath, 1) # msiOpenDatabaseModeTransact
        $files = $database.OpenView('SELECT `File`, `FileName`, `Language` FROM `File`')
        $files.Execute()
        $languageView = $database.OpenView('SELECT `Language` FROM `File`')
        $languageView.Execute()
        $languageRecord = $installer.CreateRecord(1)
        $updated = $false

        while ($null -ne ($file = $files.Fetch())) {
            try {
                $language = $file.StringData(3)
                if (-not $language) { continue }

                # Use Windows Installer's own field validator, which enforces the same rules as ICE03.
                $languageRecord.StringData(1) = $language
                try {
                    $languageView.Modify(10, $languageRecord) # msiViewModifyValidateField
                } catch [System.Runtime.InteropServices.COMException] {
                    # 12: invalid language ID; 28: string exceeds the column width.
                    if ($languageView.GetError() -notin @('12Language', '28Language')) { throw }

                    # Keep the product language when the file declares it; otherwise use language-neutral metadata.
                    $replacement = if ($language.Split(',') -contains $productLanguage) { $productLanguage } else { '0' }
                    $file.StringData(3) = $replacement
                    $files.Modify(2, $file) # msiViewModifyUpdate
                    $updated = $true
                    Write-Host "Normalized MSI file language to $replacement for $($file.StringData(2)) ($($file.StringData(1)))." -f Yellow
                }
            } finally {
                [void][System.Runtime.InteropServices.Marshal]::FinalReleaseComObject($file)
                $file = $null
            }
        }

        $languageView.Close()
        $files.Close()
        if ($updated) { $database.Commit() }
    } finally {
        foreach ($object in $languageRecord, $languageView, $files, $database, $installer) {
            if ($null -ne $object) {
                [void][System.Runtime.InteropServices.Marshal]::FinalReleaseComObject($object)
            }
        }
    }
}

function Create-MSI-Package {
    param (
        [string] $repositoryRootPath,
        [string] $buildPath,
        [string] $contentPath,
        [string] $archivePath,
        [string] $thumbprint,
        [bool] $newGui
    )

    Write-Host "Creating MSI package ..."

    $wixVersion = "5.0.2" # Keep in sync with installer/windows/msi/dotnet-tools.json
    $culture = "en-US"
    $appName = Get-Package-Name -msi
    $version = Get-Version -IncludeBuildVersion $true
    $msiVersion = Get-Msi-Version -Version $version
    Write-Host "MSI version: $msiVersion (application version: $version)"

    $overlayConstants = Get-Content "$repositoryRootPath/extensions/windows/standard/KDOverlays/OverlayConstants.h" -Raw
    $overlayGuids = @{}
    foreach ($overlay in @("Error", "Ok", "Sync", "Warning")) {
        if ($overlayConstants -notmatch "#define\s+OVERLAY_GUID_$($overlay.ToUpper())\s+L`"(\{[0-9A-Fa-f-]+\})`"") {
            Write-Host "Overlay GUID OVERLAY_GUID_$($overlay.ToUpper()) not found." -f Red
            exit 1
        }
        $overlayGuids[$overlay] = $Matches[1]
    }

    $installerPath = Get-Installer-Path -ContentPath $contentPath -msi
    Clean $installerPath

    Push-Location "$repositoryRootPath/installer/windows/msi"
    try {
        dotnet tool restore
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        dotnet tool run wix extension add -g "WixToolset.Util.wixext/$wixVersion"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        $wixArgs = @(
            "kDrive.wxs",
            "-arch", "x64",
            "-ext", "WixToolset.Util.wixext/$wixVersion",
            "-culture", $culture,
            "-loc", "kDrive.en-us.wxl",
            "-d", "AppVersion=$version",
            "-d", "MsiVersion=$msiVersion",
            "-d", "PayloadDir=$($archivePath.Replace('/', '\'))",
            "-d", "AppxDir=$("$contentPath/vfs_appx_directory".Replace('/', '\'))",
            "-d", "IconPath=$(Get-Icon-Path -BuildPath $buildPath -NewGui $newGui)",
            "-d", "OverlayGuidError=$($overlayGuids.Error)",
            "-d", "OverlayGuidOk=$($overlayGuids.Ok)",
            "-d", "OverlayGuidSync=$($overlayGuids.Sync)",
            "-d", "OverlayGuidWarning=$($overlayGuids.Warning)",
            "-intermediatefolder", "$buildPath/msi",
            "-pdb", "$buildPath/msi/$([System.IO.Path]::ChangeExtension($appName, '.wixpdb'))",
            "-o", $installerPath
        )
        dotnet tool run wix build -wx @wixArgs
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        Repair-Msi-FileLanguages -InstallerPath $installerPath -ProductLanguage ([cultureinfo]::GetCultureInfo($culture).LCID)

        # ICE61 reports the same-version upgrades allowed by MajorUpgrade/@AllowSameVersionUpgrades.
        dotnet tool run wix msi validate -wx -sice ICE61 $installerPath
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    } finally {
        Pop-Location
    }

	# Sign final installer

	if (Test-Path -Path $installerPath) {
		Sign-File -FilePath $installerPath -Thumbprint $thumbprint -Description $appName
		Write-Host ("$installerPath signed successfully.") -f Green
	}
	else {
		Write-Host ("$installerPath not found. Unable to sign final installer.") -f Red
		exit 1
	}

	Write-Host "MSI package created."
}

function Package-RecoveryUpdater {
    param (
        [string] $buildPath,
        [string] $contentPath,
        [string] $thumbprint,
        [bool] $newGui
    )

    $updaterExe = "$buildPath/bin/kDriveRecoveryUpdater.exe"
    if (-not (Test-Path $updaterExe)) {
        Write-Host "kDriveRecoveryUpdater.exe not found at '$updaterExe', skipping recovery updater packaging." -f Yellow
        return
    }

    Write-Host "Packaging recovery updater ..." -f Cyan

    $stagingDir = "$buildPath/updater-sfx"
    if (Test-Path $stagingDir) { Remove-Item -Recurse -Force $stagingDir }
    New-Item -ItemType Directory -Path $stagingDir -Force | Out-Null

    Copy-Item $updaterExe -Destination "$stagingDir/kDriveRecoveryUpdater.exe"

    # Run windeployqt to bundle Qt dependencies
    $windeployqt = "$env:QTDIR\bin\windeployqt.exe"
    if (Test-Path $windeployqt) {
        & $windeployqt "$stagingDir/kDriveRecoveryUpdater.exe"
        if ($LASTEXITCODE -ne 0) {
            Write-Host "windeployqt failed for recovery updater." -f Red
            exit $LASTEXITCODE
        }
    } else {
        Write-Host "windeployqt not found at '$windeployqt', skipping Qt deployment." -f Yellow
    }

    # Copy Poco and other Conan dependencies
    $find_dep_script = "$repositoryRootPath/infomaniak-build-tools/conan/find_conan_dep.ps1"
    $packages = @(
        @{ Name = "xxhash";    Dlls = @("xxhash") },
        @{ Name = "log4cplus"; Dlls = @("log4cplus") },
        @{ Name = "openssl";   Dlls = @("libcrypto-3-x64", "libssl-3-x64") },
        @{ Name = "sentry";    Dlls = @("sentry") },
        @{ Name = "poco";      Dlls = @("PocoCrypto", "PocoFoundation", "PocoJSON", "PocoNet", "PocoNetSSL", "PocoUtil", "PocoXML") }
    )
    foreach ($pkg in $packages) {
        $depArgs = @{ Package = $pkg.Name; BuildDir = $buildPath }
        $binFolder = & $find_dep_script @depArgs
        foreach ($dll in $pkg.Dlls) {
            $dllPath = "$binFolder/$dll.dll"
            if (-not (Test-Path $dllPath)) {
                Write-Host "Missing DLL: $dll.dll" -ForegroundColor Red
                exit 1
            }
            Copy-Item $dllPath -Destination $stagingDir
        }
    }

    # Sign the updater executable
    Sign-File -FilePath "$stagingDir/kDriveRecoveryUpdater.exe" -Thumbprint $thumbprint -Description "kDriveRecoveryUpdater"

    # Create NSIS installer
    $version = Get-Version -IncludeBuildVersion $true
    $sfxExe = "$contentPath/kDriveRecoveryUpdater-$version.exe"
    $nsiTemplate = "$repositoryRootPath/infomaniak-build-tools/windows/recovery-updater.nsi"
    $nsiFile = "$buildPath/recovery-updater.nsi"
    $iconPath = Get-Icon-Path -buildPath $buildPath -newGui $newGui

    $nsiContent = Get-Content $nsiTemplate -Raw
    $nsiContent = $nsiContent -replace '@{output}', ($sfxExe -replace '/', '\')
    $nsiContent = $nsiContent -replace '@{staging}', ($stagingDir -replace '/', '\')
    $nsiContent = $nsiContent -replace '@{icon}', ($iconPath -replace '/', '\')
    $nsiContent = $nsiContent -replace '@{version}', $version
    Set-Content -Path $nsiFile -Value $nsiContent -Encoding UTF8

    & makensis $nsiFile
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Failed to build recovery updater NSIS installer." -f Red
        exit $LASTEXITCODE
    }

    # Sign the final executable
    Sign-File -FilePath $sfxExe -Thumbprint $thumbprint -Description "kDriveRecoveryUpdater"

    # Clean up temporary files
    Remove-Item -Recurse -Force $stagingDir -ErrorAction SilentlyContinue
    Remove-Item -Force $nsiFile -ErrorAction SilentlyContinue

    Write-Host "Recovery updater installer created: $sfxExe" -f Green
}

# Counts the signatures performed during the build (billed per signature by DigiCert KeyLocker).
# Requires an elevated shell: the build continues without counting otherwise.
function Start-Signature-Count {
    try {
        $null = & $measureSignatureUsageScript Start 6>$null
        Write-Host "Counting the signatures performed during the build."
        return $true
    } catch {
        Write-Warning "The signatures performed during the build are not counted: $($_.Exception.Message)"
        return $false
    }
}

function Stop-Signature-Count {
    param (
        [string] $thumbprint
    )

    # The event log receives the signature events asynchronously: let it record the last ones.
    Start-Sleep -Seconds 5
    try {
        & $measureSignatureUsageScript Stop -Thumbprint $thumbprint
    } catch {
        Write-Warning "Failed to count the signatures performed during the build: $($_.Exception.Message)"
    }
}

#################################################################################################
#                                                                                               #
#                                           COMMANDS                                            #
#                                                                                               #
#################################################################################################

$msbuildPath = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" "-version" "18.0" "-products" "*" "-requires" "Microsoft.Component.MSBuild" "-find" "MSBuild\**\Bin\MSBuild.exe"
$7zaPath = "${env:ProgramFiles}\7-Zip\7za.exe"

Write-Host "Using MSBuild at: $msbuildPath"
Set-Alias msbuild $msbuildPath
Set-Alias 7za $7zaPath

#################################################################################################
#                                                                                               #
#                                           PARAMETERS                                          #
#                                                                                               #
#################################################################################################

if ($help) {
    Write-Host ("
    Infomaniak kDrive - Desktop
    Copyright (C) 2023-2026 Infomaniak Network SA
   
    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.
   
    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.
   
    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.


This script will build the kDrive application according to the CMakeLists.txt file located in the root folder of the project.
A folder will be created at the root of the project directory named after the current Configuration to hold all the files.
For example, should you run the script with 'Release' as buildType, a folder named build-Release will be created.
Inside, you will find the build folder, install folder, and kDrive installer.

Parameters :
    `t-buildType`t: The configuration requested for the app, either Debug or Release (will default to Release)
    `t-repositoryRootPath`t`t: The path to the root of the kdrive project folder (will default to the current directory)
    `t-clean`t`t: Optional parameter for files cleaning. The following are available :
    `t`tbuild`t`t: Remove all the built files, located in '$repositoryRootPath/build-windows/build', then exit the script
    `t`text`t`t`t: Remove the extension files, located in '$vfsDir', then exit the script
    `t`tall`t`t`t: Remove all the files, located in '$repositoryRootPath/build-windows', then exit the script
    `t`tremake`t`t: Remove all the files, then rebuild the project
    `t-ext`t`t`t: Rebuild and redeploy the windows extension
    `t-ci`t`t`t: Use the CI build configuration
    `t-coverage`t`t: Enable coverage computation
    `t-unitTests`t`t: Enable unit tests build
    `t-guiOnly`t`t: Build only the Windows GUI without server dependencies or packaging
    `t-msi`t`t`t: Also build the MSI installer from the NSIS installer payload
    ") -f Cyan

    Write-Host ("It is mandatory that all dependencies are already built and installed before building.
To run this script, you will need to call it from the Native Tools Command Prompt for VS.
Alternatively, you can run vcvars64.bat from your command prompt (usually located in C:\Program Files (x86)\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build)
This is required to make the compiler work with CMake.
To avoid issues with the NSIS packaging, please use NSIS version 3.03.
The installer packages are first compressed using 7za.exe, you will need to have it installed.
The MSI installer (-msi) is built with the WiX Toolset CLI pinned in installer/windows/msi/dotnet-tools.json, restored automatically with the .NET SDK.") -f Yellow
    
    exit
}

Clean $archiveDataPath

switch -regex ($clean.ToLower()) {
    "b(uild)?" {
        Write-Host "Removing kDrive built files" -f Yellow
        Clean $buildPath
        Write-Host "Done, exiting" -f Yellow
        exit 
    }

    "ext" {
        Write-Host "Removing extension files" -f Yellow
        Clean $vfsDir
        Write-Host "Done, exiting" -f Yellow
        exit
    }

    "all" {
        Write-Host "Removing all generated files" -f Yellow 
        Clean $contentPath
        Clean $vfsDir
        Write-Host "Done, exiting" -f Yellow
        exit
    }

    "re(make)?" {
        Write-Host "Removing all generated files" -f Yellow
        Clean $contentPath
        Clean $vfsDir
        Write-Host "Done, rebuilding" -f Yellow
    }
    default {}
}

Write-Host
Write-Host "Build of type $buildType."
Write-Host


#################################################################################################
#                                                                                               #
#                                           COVERAGE                                            #
#                                                                                               #
#################################################################################################

$res = Set-Bullseye-Coverage $coverage
if ($res -ne 0) {
    if (($ci -and $buildType -eq "Release") -or $coverage) {
        $outputString = "disable"
        if ($coverage) {
            $outputString = "enable"
        }
        Write-Host "Failed to $outputString code coverage computation. Aborting." -f Red
        exit $res
    }
    else {
        Write-Host "Ignoring error returned by Set-Bullseye-Coverage because this is not a CI build." -f Yellow
    }
}

#################################################################################################
#                                                                                               #
#                                           EXTENSION                                           #
#                                                                                               #
#################################################################################################
if($thumbprint) {
    Write-Host "Using certificate with thumbprint: $thumbprint" -f Green
} else {
    Write-Warning "No certificate thumbprint provided. The extension will not be signed."
    Exit 1
}

$signatureCountStarted = Start-Signature-Count
# Stop the count even if the build exits early: stopping it restores the system settings it changed.
try {
    if (!(Test-Path "$vfsDir\vfs.dll") -or $ext) {
        Build-Extension -RepositoryRootPath $repositoryRootPath -ContentPath $contentPath -ExtPath $extPath -BuildType $buildType -Thumbprint $thumbprint

        if ($LASTEXITCODE -ne 0) {
            Write-Host "Failed to build the extension. Aborting." -f Red
            exit $LASTEXITCODE
        }
    }

    #################################################################################################
    #                                                                                               #
    #                                           CMAKE                   	                        #
    #                                                                                               #
    #################################################################################################

    CMake-Build-And-Install -RepositoryRootPath $repositoryRootPath -InstallPath $installPath -VfsDir $vfsDir -Ci $ci -NewGui $newGui

    if ($LASTEXITCODE -ne 0) {
        Write-Host "CMake build failed. Aborting." -f Red
        exit $LASTEXITCODE
    }

    #################################################################################################
    #                                                                                               #
    #                                           NSIS SETUP                                          #
    #                                                                                               #
    #################################################################################################

    Set-Up-NSIS -BuildPath $buildPath -ContentPath $contentPath -ExtPath $extPath -VfsDir $vfsDir -ArchiveName $archiveName -ArchivePath $archivePath -ArchiveDataPath $archiveDataPath -Thumbprint $thumbprint -Ci $ci -NewGui $newGui

    if ($LASTEXITCODE -ne 0) {
        Write-Host "NSIS setup failed. Aborting." -f Red
        exit $LASTEXITCODE
    }

    #################################################################################################
    #                                                                                               #
    #                                       ARCHIVE PREPARATION                                     #
    #                                                                                               #
    #################################################################################################

    Prepare-Archive -BuildType $buildType -BuildPath $buildPath -VfsDir $vfsDir -ArchivePath $archivePath -Ci $ci -NewGuiDir "$buildPath/bin/client" -NewGui $newGui -Thumbprint $thumbprint
    if ($LASTEXITCODE -ne 0)
    {
        Write-Host "Archive preparation failed. Aborting." -f Red
        exit $LASTEXITCODE
    }

    #################################################################################################
    #                                                                                               #
    #                                       ARCHIVE CREATION                                        #
    #                                                                                               #
    #################################################################################################

    Create-Archive -RepositoryRootPath $repositoryRootPath -BuildPath $buildPath -ContentPath $contentPath -InstallPath $installPath -Archivename $archiveName -ArchivePath $archivePath -Ci $ci -Thumbprint $thumbprint
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Archive creation failed ($LASTEXITCODE) . Aborting." -f Red
        exit $LASTEXITCODE
    }


    #################################################################################################
    #                                                                                               #
    #                                     MSI PACKAGE CREATION                                      #
    #                                                                                               #
    #################################################################################################

    if ($msi) {
        Create-MSI-Package -RepositoryRootPath $repositoryRootPath -BuildPath $buildPath -ContentPath $contentPath -ArchivePath $archivePath -Thumbprint $thumbprint -NewGui $newGui
        if ($LASTEXITCODE -ne 0) {
            Write-Host "MSI package creation failed ($LASTEXITCODE) . Aborting." -f Red
            exit $LASTEXITCODE
        }
    }


    #################################################################################################
    #                                                                                               #
    #                                RECOVERY UPdater PACKAGING                                     #
    #                                                                                               #
    #################################################################################################

    if ($ci) {
        Package-RecoveryUpdater -BuildPath $buildPath -ContentPath $contentPath -Thumbprint $thumbprint -NewGui $newGui
        if ($LASTEXITCODE -ne 0) {
            Write-Host "Recovery updater packaging failed ($LASTEXITCODE) . Aborting." -f Red
            exit $LASTEXITCODE
        }
    }
} finally {
    if ($signatureCountStarted) {
        Stop-Signature-Count -Thumbprint $thumbprint
    }
}


#################################################################################################
#                                                                                               #
#                                              CLEAN-UP                                         #
#                                                                                               #
#################################################################################################

Copy-Item -Path "$buildPath\kDrive*.pdb" -Destination $contentPath
Remove-Item $archiveDataPath

#################################################################################################
#                                                                                               #
#                                         UPLOAD INVITE                                         #
#                                                                                               #
#################################################################################################

if (!$ci) {
    Write-Host "Packaging done."
    Write-Host "Run the upload script to generate the update file and upload the new version."
}
