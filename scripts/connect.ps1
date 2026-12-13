# DeskPort zero-install terminal launcher for Windows (x64 & ARM64).
# Usage (PowerShell 5.1+ / PowerShell 7+):
#   & ([scriptblock]::Create((irm https://keithxc.github.io/deskport/connect.ps1))) dpk1.<KEY>
#   & ([scriptblock]::Create((irm https://keithxc.github.io/deskport/connect.ps1))) --window dpk1.<KEY>
#   $env:DESKPORT_KEY = "dpk1.<KEY>"; irm https://keithxc.github.io/deskport/connect.ps1 | iex
#
# Environment overrides:
#   DESKPORT_BIN                Use a specific local deskport.exe without downloading.
#   DESKPORT_VERSION            Pin a release version (e.g. 2.9.5 or v2.9.5; default: latest).
#   DESKPORT_DOWNLOAD_BASE_URL  Base URL containing release assets and SHA256SUMS.txt.
#   DESKPORT_CACHE_DIR          Override local cache directory.
#   DESKPORT_FORCE_DOWNLOAD=1   Skip pre-installed DeskPort and use cached download.
#   DESKPORT_KEY                Connect key or saved host when not passed as an argument.

$ErrorActionPreference = 'Stop'
$Repo = 'keithxc/deskport'
$DefaultVersion = '2.9.5'
$PagesUrl = 'https://keithxc.github.io/deskport/connect.ps1'

function Write-Info([string]$Msg) {
    [Console]::Error.WriteLine($Msg)
}

function Fail([string]$Msg) {
    [Console]::Error.WriteLine("deskport-connect: $Msg")
    exit 1
}

function Show-Usage {
    Write-Info @"
DeskPort zero-install terminal launcher (Windows x64 & ARM64)

Usage:
  & ([scriptblock]::Create((irm $PagesUrl))) <KEY|HOST> [connect options]
  `$env:DESKPORT_KEY = '<KEY>'; irm $PagesUrl | iex

One-line SSH flow:
  `$k = (ssh user@host deskport key --raw).Trim(); & ([scriptblock]::Create((irm $PagesUrl))) `$k

All extra flags (--renderer, --fps, --data-saver, --no-audio, --no-resize, --window, --takeover, -y)
are forwarded directly to `deskport connect`.
"@
}

function Test-SupportsConnect([string]$ExePath) {
    if (-not $ExePath -or -not (Test-Path -LiteralPath $ExePath)) { return $false }
    try {
        & $ExePath connect --help *> $null
        return ($LASTEXITCODE -eq 0)
    } catch {
        return $false
    }
}

function Find-InstalledBin {
    if ($env:DESKPORT_BIN) {
        if (-not (Test-Path -LiteralPath $env:DESKPORT_BIN)) {
            Fail "DESKPORT_BIN does not exist: $($env:DESKPORT_BIN)"
        }
        return $env:DESKPORT_BIN
    }
    if ($env:DESKPORT_FORCE_DOWNLOAD -eq '1') { return $null }

    $cmd = Get-Command deskport -ErrorAction SilentlyContinue
    if ($cmd -and (Test-SupportsConnect $cmd.Source)) { return $cmd.Source }

    $candidates = @(
        (Join-Path $env:ProgramFiles 'DeskPort\bin\deskport.exe'),
        (Join-Path $env:LOCALAPPDATA 'Programs\DeskPort\bin\deskport.exe')
    )
    foreach ($cand in $candidates) {
        if (Test-SupportsConnect $cand) { return $cand }
    }
    return $null
}

function Resolve-Version {
    if ($env:DESKPORT_VERSION) {
        return ($env:DESKPORT_VERSION -replace '^v', '')
    }
    if ($env:DESKPORT_DOWNLOAD_BASE_URL) {
        return $DefaultVersion
    }
    try {
        $req = [System.Net.HttpWebRequest]::Create("https://github.com/$Repo/releases/latest")
        $req.AllowAutoRedirect = $true
        $req.UserAgent = 'DeskPort-Connect-Launcher'
        $resp = $req.GetResponse()
        $finalUri = $resp.ResponseUri.AbsoluteUri
        $resp.Close()
        if ($finalUri -match '/releases/tag/v?([^/?#]+)') {
            return $Matches[1]
        }
    } catch {
    }
    return $DefaultVersion
}

function Lookup-Sha256([string[]]$Lines, [string]$AssetName) {
    foreach ($line in $Lines) {
        if ($line -match '^\s*([0-9a-fA-F]{64})\s+\*?(.+?)\s*$') {
            $hash = $Matches[1].ToLowerInvariant()
            $name = Split-Path -Leaf $Matches[2]
            if ($name -eq $AssetName) { return $hash }
        }
    }
    return $null
}

function Locate-CachedBin([string]$Dir) {
    $candidates = @(
        (Join-Path $Dir 'deskport-connect.exe'),
        (Join-Path $Dir 'bin\deskport.exe'),
        (Join-Path $Dir 'deskport.exe')
    )
    foreach ($c in $candidates) {
        if (Test-Path -LiteralPath $c) { return $c }
    }
    if (Test-Path -LiteralPath $Dir) {
        $nested = Get-ChildItem -LiteralPath $Dir -Filter 'deskport.exe' -Recurse -Depth 3 -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($nested) { return $nested.FullName }
    }
    return $null
}

function Get-WindowsArch {
    $raw = if ($env:PROCESSOR_ARCHITEW6432) { $env:PROCESSOR_ARCHITEW6432 } else { $env:PROCESSOR_ARCHITECTURE }
    switch -Regex ($raw) {
        '^(AMD64|x86_64|x64)$' { return 'x64' }
        '^(ARM64|aarch64)$'    { return 'arm64' }
        default { Fail "Unsupported Windows architecture ($raw). Windows x64 and ARM64 are supported." }
    }
}

function Download-AndCache([string]$Version, [string]$Arch, [string]$CacheBase, [string]$BaseUrl) {
    $cacheDir = Join-Path $CacheBase "$Version-windows-$Arch"
    $existing = Locate-CachedBin $cacheDir
    if ($existing) { return $existing }

    $prevProgress = $ProgressPreference
    $ProgressPreference = 'SilentlyContinue'
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12 -bor [Net.ServicePointManager]::SecurityProtocol
    New-Item -ItemType Directory -Force -Path $CacheBase | Out-Null
    $tmp = Join-Path $CacheBase ('.download-' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
    New-Item -ItemType Directory -Force -Path $tmp | Out-Null

    try {
        $sumsFile = Join-Path $tmp 'SHA256SUMS.txt'
        $sumsOk = $false
        $sumCandidates = if ($Arch -eq 'arm64') { @('SHA256SUMS.txt', 'SHA256SUMS-windows-arm64.txt') } else { @('SHA256SUMS.txt', 'SHA256SUMS-windows.txt') }
        foreach ($sumName in $sumCandidates) {
            try {
                Invoke-WebRequest -UseBasicParsing -Uri "$BaseUrl/$sumName" -OutFile $sumsFile
                if ((Get-Item -LiteralPath $sumsFile).Length -gt 0) { $sumsOk = $true; break }
            } catch {
            }
        }
        if (-not $sumsOk) { Fail "Could not fetch release SHA256SUMS from $BaseUrl." }
        $sumLines = Get-Content -LiteralPath $sumsFile

        $candidates = @(
            "deskport-connect-$Version-windows-$Arch.zip",
            "deskport-connect-$Version-windows-$Arch.exe",
            "DeskPort-$Version-windows-$Arch-portable-full.zip",
            "DeskPort-$Version-windows-$Arch-portable.zip"
        )
        $asset = $null
        $expectedSha = $null
        foreach ($cand in $candidates) {
            $sha = Lookup-Sha256 $sumLines $cand
            if ($sha) { $asset = $cand; $expectedSha = $sha; break }
        }
        if (-not $asset) {
            Fail "No matching Windows $Arch asset found in $BaseUrl/SHA256SUMS.txt (version $Version)."
        }

        Write-Info "Downloading $asset (DeskPort $Version)..."
        $archive = Join-Path $tmp $asset
        Invoke-WebRequest -UseBasicParsing -Uri "$BaseUrl/$asset" -OutFile $archive

        $actualSha = (Get-FileHash -Algorithm SHA256 -LiteralPath $archive).Hash.ToLowerInvariant()
        if ($actualSha -ne $expectedSha) {
            Fail "SHA-256 verification failed for $asset (expected $expectedSha, got $actualSha)."
        }
        Write-Info "Verified SHA-256 for $asset."

        $stage = Join-Path $tmp 'stage'
        New-Item -ItemType Directory -Force -Path $stage | Out-Null
        if ($asset.EndsWith('.zip')) {
            Expand-Archive -LiteralPath $archive -DestinationPath $stage -Force
        } elseif ($asset.EndsWith('.exe')) {
            Copy-Item -LiteralPath $archive -Destination (Join-Path $stage 'deskport-connect.exe')
        } else {
            Fail "Unsupported package format: $asset"
        }

        if (Test-Path -LiteralPath $cacheDir) {
            Remove-Item -LiteralPath $cacheDir -Recurse -Force
        }
        Move-Item -LiteralPath $stage -Destination $cacheDir
    } finally {
        $ProgressPreference = $prevProgress
        Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
    }

    $bin = Locate-CachedBin $cacheDir
    if (-not $bin) { Fail "Could not find deskport.exe inside $asset." }
    return $bin
}

$connectArgs = @($args)
if ($connectArgs -contains '--script-help') {
    Show-Usage
    exit 0
}
if ($connectArgs.Count -eq 0) {
    if ($env:DESKPORT_KEY) {
        $connectArgs = @($env:DESKPORT_KEY)
    } else {
        Show-Usage
        exit 2
    }
}

$winArch = Get-WindowsArch

$bin = Find-InstalledBin
if (-not $bin) {
    $version = Resolve-Version
    $baseUrl = if ($env:DESKPORT_DOWNLOAD_BASE_URL) { $env:DESKPORT_DOWNLOAD_BASE_URL.TrimEnd('/') } else { "https://github.com/$Repo/releases/download/v$version" }
    $cacheBase = if ($env:DESKPORT_CACHE_DIR) { $env:DESKPORT_CACHE_DIR } else { Join-Path $env:LOCALAPPDATA 'DeskPort\connect' }
    $bin = Download-AndCache $version $winArch $cacheBase $baseUrl
}

if (-not (Test-SupportsConnect $bin)) {
    Fail "Selected DeskPort binary ($bin) does not support ``deskport connect``. Set DESKPORT_FORCE_DOWNLOAD=1 or upgrade DeskPort."
}

& $bin connect @connectArgs
exit $LASTEXITCODE
