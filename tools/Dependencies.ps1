[CmdletBinding()]
param(
    [ValidateSet('Check', 'Export', 'Restore')]
    [string]$Action = 'Check',
    [string]$ProjectsRoot = '',
    [string]$BundleDirectory = '',
    [string]$LockFile = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (-not $ProjectsRoot) { $ProjectsRoot = Join-Path $PSScriptRoot '../../..' }
if (-not $LockFile) { $LockFile = Join-Path $PSScriptRoot '../dependencies.lock.json' }
$ProjectsRoot = [IO.Path]::GetFullPath($ProjectsRoot).TrimEnd('\', '/')
$lock = Get-Content -LiteralPath $LockFile -Raw | ConvertFrom-Json
if ($lock.schema_version -ne 1) { throw 'Unsupported dependency lock schema.' }
if (@($lock.dependencies).Count -eq 0) { throw 'The dependency lock is empty.' }
if ($BundleDirectory) { $BundleDirectory = [IO.Path]::GetFullPath($BundleDirectory) }
if ($Action -eq 'Export' -and -not $BundleDirectory) {
    throw 'Export requires -BundleDirectory <new-or-empty-directory>.'
}

function Invoke-Git([string[]]$GitArguments) {
    $previousPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        $output = @(& git @GitArguments 2>&1)
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $previousPreference }
    $message = ($output | ForEach-Object { $_.ToString() }) -join "`n"
    if ($code -ne 0) { throw "git $($GitArguments -join ' ') failed ($code): $message" }
    return $message.Trim()
}

function Assert-LockedCheckout($Dependency, [string]$Checkout) {
    if (-not (Test-Path -LiteralPath (Join-Path $Checkout '.git'))) {
        throw "$($Dependency.name): missing Git checkout at $Checkout. Run Restore first."
    }
    $head = Invoke-Git @('-C', $Checkout, 'rev-parse', 'HEAD')
    if ($head -ne $Dependency.revision) {
        throw "$($Dependency.name): expected $($Dependency.revision), found $head. Existing checkouts are never reset; use a separate ProjectsRoot or update the lock intentionally."
    }
    $status = Invoke-Git @('-C', $Checkout, 'status', '--porcelain', '--untracked-files=normal')
    if ($status) { throw "$($Dependency.name): checkout has local changes: $status" }
}

$entries = @()
$names = @{}
foreach ($dependency in $lock.dependencies) {
    if ($dependency.name -notmatch '^[A-Za-z][A-Za-z0-9_-]*$' -or
        $dependency.revision -notmatch '^[0-9a-f]{40}$' -or
        [IO.Path]::IsPathRooted($dependency.path)) {
        throw 'Invalid name, immutable revision, or relative path in dependency lock.'
    }
    if ($names.ContainsKey($dependency.name)) { throw "Duplicate dependency: $($dependency.name)" }
    $names[$dependency.name] = $true
    $checkout = [IO.Path]::GetFullPath((Join-Path $ProjectsRoot $dependency.path))
    if (-not $checkout.StartsWith($ProjectsRoot + [IO.Path]::DirectorySeparatorChar,
            [StringComparison]::OrdinalIgnoreCase)) {
        throw "Dependency path escapes ProjectsRoot: $($dependency.path)"
    }
    $bundle = if ($BundleDirectory) { Join-Path $BundleDirectory "$($dependency.name).bundle" } else { '' }
    $source = if ($bundle -and (Test-Path -LiteralPath $bundle -PathType Leaf)) { $bundle } else { [string]$dependency.repository }
    $exists = Test-Path -LiteralPath $checkout
    if ($Action -eq 'Restore' -and $exists) {
        Assert-LockedCheckout $dependency $checkout
    } elseif ($Action -eq 'Restore' -and -not $source) {
        throw "$($dependency.name) has no published repository. Supply -BundleDirectory containing $($dependency.name).bundle from Export."
    } elseif ($Action -eq 'Export') {
        # Bundles contain committed history only; local work is never exported.
        $null = Invoke-Git @('-C', $checkout, 'cat-file', '-e', "$($dependency.revision)^{commit}")
        $branches = Invoke-Git @('-C', $checkout, 'branch', '--all', '--contains', $dependency.revision)
        if (-not $branches) { throw "$($dependency.name): locked commit is not reachable from a branch for export." }
    }
    $entries += [pscustomobject]@{ Dependency = $dependency; Checkout = $checkout; Bundle = $bundle; Source = $source; Exists = $exists }
}

if ($Action -eq 'Export') {
    if ((Test-Path -LiteralPath $BundleDirectory) -and
        @(Get-ChildItem -LiteralPath $BundleDirectory -Force).Count -gt 0) {
        throw 'BundleDirectory must be new or empty; existing exports are never overwritten.'
    }
    $null = New-Item -ItemType Directory -Path $BundleDirectory -Force
}
foreach ($entry in $entries) {
    $dependency = $entry.Dependency
    switch ($Action) {
        'Check' { Assert-LockedCheckout $dependency $entry.Checkout }
        'Export' {
            $null = Invoke-Git @('-C', $entry.Checkout, 'bundle', 'create', $entry.Bundle, '--all')
            $null = Invoke-Git @('-C', $entry.Checkout, 'bundle', 'verify', $entry.Bundle)
        }
        'Restore' {
            if (-not $entry.Exists) {
                $null = New-Item -ItemType Directory -Path (Split-Path -Parent $entry.Checkout) -Force
                $null = Invoke-Git @('clone', '--no-checkout', '--', $entry.Source, $entry.Checkout)
                $null = Invoke-Git @('-C', $entry.Checkout, 'checkout', '--detach', $dependency.revision)
                if ($dependency.repository) {
                    $null = Invoke-Git @('-C', $entry.Checkout, 'remote', 'set-url', 'origin', [string]$dependency.repository)
                } else {
                    $null = Invoke-Git @('-C', $entry.Checkout, 'remote', 'remove', 'origin')
                }
                Assert-LockedCheckout $dependency $entry.Checkout
            }
        }
    }
    Write-Host "$Action $($dependency.name): $($dependency.revision)"
}
if ($Action -eq 'Export') {
    Copy-Item -LiteralPath $LockFile -Destination (Join-Path $BundleDirectory 'dependencies.lock.json')
    Write-Host 'Exported committed dependency history. Transfer the bundles privately with the matching game checkout.'
}
