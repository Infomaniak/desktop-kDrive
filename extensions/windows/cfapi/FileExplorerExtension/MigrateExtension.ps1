# Keep the existing package when the identity is unchanged. Removing it while the
# application is syncing can delete dehydrated placeholders from its sync roots.
param (
    [Parameter(Mandatory = $true)]
    [string] $PackageFamilyName
)

$ErrorActionPreference = 'Stop'
$packageName = 'Infomaniak.kDrive.Extension'
$syncRootManagerPath = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer\SyncRootManager'
$publisherId = $PackageFamilyName.Substring($PackageFamilyName.LastIndexOf('_') + 1)

$oldPackages = @(Get-AppxPackage -AllUsers -Name $packageName -ErrorAction SilentlyContinue |
    Where-Object { $_.PackageFamilyName -ne $PackageFamilyName })
$oldProvisionedPackages = @(Get-AppxProvisionedPackage -Online |
    Where-Object {
        $_.DisplayName -eq $packageName -and
        ($_.PackageName -split '_')[-1] -ne $publisherId
    })

if ($oldPackages.Count -eq 0 -and $oldProvisionedPackages.Count -eq 0) {
    return
}

# Detach old package AUMIDs before removing either provisioned or per-user packages.
Get-ChildItem -LiteralPath $syncRootManagerPath -ErrorAction SilentlyContinue |
    Where-Object {
        $_.GetValue('') -eq 'kDrive' -and
        $_.GetValue('AUMID') -and
        $_.GetValue('AUMID') -ne "$PackageFamilyName!App"
    } |
    ForEach-Object {
        Remove-ItemProperty -LiteralPath $_.PSPath -Name 'AUMID' -ErrorAction Stop
    }

foreach ($package in $oldProvisionedPackages) {
    Remove-AppxProvisionedPackage -Online -AllUsers -PackageName $package.PackageName -ErrorAction Stop
}

foreach ($package in $oldPackages) {
    Remove-AppxPackage -AllUsers -Package $package.PackageFullName -ErrorAction Stop
}
