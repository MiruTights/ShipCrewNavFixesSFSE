[CmdletBinding()]
param(
    [ValidateSet('Release', 'Dev', 'ReleaseProbe', 'CompatibilityProbe', 'All')]
    [string]$Mode = 'Release'
)

$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    if (Test-Path ./build.local.ps1) { . ./build.local.ps1 }
    $xmake = if ($env:XMAKE_EXE) { $env:XMAKE_EXE } else { 'xmake' }
    & ./tools/prepare-decoder.ps1
    $name = 'Mosher_ShipCrewNavFixes'
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $variants = if ($Mode -eq 'All') { 'Release', 'Dev' } else { $Mode }
    foreach ($variant in $variants) {
        $compat = $variant -eq 'CompatibilityProbe'
        $binary = if ($compat) { $name + '_CompatibilityProbe' } else { $name }
        $probe = $variant -eq 'ReleaseProbe'
        $switch = if ($probe) { 'y' } else { 'n' }
        $buildDir = if ($probe) { 'build/probe' } else { 'build' }
        $dev = $variant -eq 'Dev'
        $profile = if ($dev) { 'releasedbg' } else { 'release' }
        & $xmake f -p windows -a x64 -m $profile -o $buildDir "--crew_probe=$switch" --toolchain=msvc --vs=2026 --vs_toolset=14.44 -y
        if ($LASTEXITCODE) { throw "$variant configuration failed." }
        & $xmake build -j 4 $binary
        if ($LASTEXITCODE) { throw "$variant build failed." }

        $dll = "$buildDir/windows/x64/$profile/$binary.dll"
        $ini = if ($dev) { 'config/dev.ini' } else { 'config/release.ini' }
        # Refuse stale or swapped artifacts, including a Dev DLL packaged as Release.
        $bytes = [IO.File]::ReadAllBytes((Resolve-Path $dll).Path)
        $ascii = [Text.Encoding]::ASCII.GetString($bytes)
        $wide = [Text.Encoding]::Unicode.GetString($bytes)
        foreach ($symbol in 'SFSEPlugin_Load', 'SFSEPlugin_Version') {
            if (!$ascii.Contains($symbol)) { throw "Missing $symbol in $dll" }
        }
        if ($ascii.Contains('PROBE_READY') -ne $probe) { throw "$variant probe mismatch." }
        if ($compat) {
            if (!$ascii.Contains('Hooks=NotInstalled') -or $wide.Contains('CrossVersionMode') -or
                $wide.Contains('RecoverEmbeddedActors')) { throw 'Invalid standalone probe.' }
        } else {
            if (!$wide.Contains('RecoverEmbeddedActors') -or
                !(Select-String -LiteralPath $ini -Pattern '^RecoverEmbeddedActors=[01]$' -Quiet)) {
                throw "$variant missing embedded recovery setting."
            }
            if (!$dev -and ($ascii.Contains('EMBED_') -or $ascii.Contains('STUCK_START') -or $ascii.Contains('CrewNav79'))) {
                throw "$variant contains Dev diagnostics."
            }
            if (!$wide.Contains('RepairWalkableSurfaces') -or
                !(Select-String -LiteralPath $ini -Pattern '^RepairWalkableSurfaces=[01]$' -Quiet)) {
                throw "$variant missing floor repair setting."
            }
            # Reject test instrumentation even when the public INI looks correct.
            if ($ascii.Contains('TASK_BIND') -ne ($dev -or $probe)) { throw "$variant binding trace mismatch" }
            if (!$dev -and !$probe) {
                foreach ($event in 'ROUTE_OFFER', 'ROUTE_RESULT', 'ROUTE_POLL', 'REQUEST_FILTER', 'GUARD_SKIP',
                    'SCOPE_READY', 'SCOPE_CACHE', 'BUILD_SCOPE', 'SCOPE_WARP', 'SCOPE_SEARCH',
                    'SCOPE_WRITE', 'SNAPSHOT pass=', 'PANEL ref=', 'BATCH ctx=', 'GLASS_INDEX') {
                    if ($ascii.Contains($event)) { throw "Unexpected Release trace: $event" }
                }
            }
            if ($wide.Contains('RelaxedTaskIdentity') -ne ($dev -or $probe)) {
                throw "$variant task identity switch mismatch"
            }
            # A stale probe INI must not be able to override the public ship-only policy.
            foreach ($key in 'ShipFixes', 'OutpostFixes') {
                if ($wide.Contains($key) -ne ($dev -or $probe)) { throw "$variant scope mismatch for $key" }
            }
            foreach ($key in 'BindCurrentTask', 'AllowPendingStartDrift', 'ProtectRecoveredRoute') {
                if ($wide.Contains($key) -ne ($dev -or $probe)) { throw "$variant key mismatch for $key" }
            }
            $devKeys = @(
                'RepairBeforeComponents',
                'PartialProgress', 'RenewProtection', 'RejoinRoute', 'RevalidateMesh',
                'ExtendWanderProgress', 'AvoidSlopeEndpoints', 'ProgressiveSmoothing', 'SequentialPortalRetry',
                'IndependentPortalRetry', 'PreserveFullChainForProgressive',
                'TraceStuckActors', 'TraceMeshAssembly', 'TraceObstacleGeometry', 'TraceSmoothing', 'TraceGlobalRetry',
                'TraceFrontier', 'TraceRouteProtection', 'TraceWarp', 'SaveMeshSnapshots', 'TraceAdaptiveWidth'
            )
            foreach ($key in $devKeys) {
                if ($wide.Contains($key) -ne $dev -or
                    (Select-String -LiteralPath $ini -SimpleMatch "$key=" -Quiet) -ne $dev) {
                    throw "$variant profile mismatch for $key"
                }
            }

        }
        $out = "dist/$variant/SFSE/Plugins"
        New-Item -ItemType Directory -Force -Path $out | Out-Null
        Copy-Item -LiteralPath $dll -Destination "$out/$binary.dll" -Force
        $files = @("$binary.dll")
        if (!$compat) {
            Copy-Item -LiteralPath $ini -Destination "$out/$name.ini" -Force
            if ($probe) {
                Add-Content -LiteralPath "$out/$name.ini" -Encoding ASCII -Value @(
                    '', '[Experimental]', '; Permit procedure changes within the same protected task.', 'RelaxedTaskIdentity=1',
                    '; Bind accepted Travel copies. Protection requires a verified binding.',
                    'BindCurrentTask=1', 'AllowPendingStartDrift=1', 'ProtectRecoveredRoute=1',
                    '', '[Scope]', '; Diagnostic overrides. Outpost fixes remain reserved.',
                    'ShipFixes=1', 'OutpostFixes=0'
                )
            }
            $hasScope = Select-String -LiteralPath "$out/$name.ini" -Pattern '^\[Scope\]$' -Quiet
            if ($hasScope -ne ($dev -or $probe)) { throw "$variant INI scope mismatch" }
            $files += "$name.ini"
        }
        # Keep all attribution and complete license texts together beside the DLL.
        $common = if ($env:COMMONLIBSF_ROOT) { $env:COMMONLIBSF_ROOT } else { 'lib/commonlibsf' }
        $decoder = 'build/deps/capstone-5.0.9/src'
        $notice = "$binary.LICENSE.txt"
        $sections = @(
            'Ship Crew Navigation Fixes by Mosher',
            'Source and build instructions: https://github.com/MiruTights/ShipCrewNavFixesSFSE',
            'Ship Crew Navigation Fixes and CommonLibSF shared components - GNU GPL version 3',
            'CommonLibSF - GPL-3.0-or-later with the exceptions reproduced below',
            (Get-Content -Raw -LiteralPath 'LICENSE' -Encoding UTF8),
            'CommonLibSF exceptions (apply to CommonLibSF)',
            (Get-Content -Raw -LiteralPath "$common/EXCEPTIONS" -Encoding UTF8),
            'Capstone 5.0.9',
            (Get-Content -Raw -LiteralPath "$decoder/LICENSE.TXT" -Encoding UTF8),
            'LLVM components in Capstone',
            (Get-Content -Raw -LiteralPath "$decoder/LICENSE_LLVM.TXT" -Encoding UTF8)
        )
        [IO.File]::WriteAllText("$PSScriptRoot/$out/$notice", ($sections -join ([Environment]::NewLine * 2)), [Text.UTF8Encoding]::new($false))
        $files += $notice
        # Allowlist package contents even if a previous build left other files.
        $zip = Join-Path $PSScriptRoot "dist/$name-$variant.zip"
        $stream = [IO.File]::Create($zip)
        try {
            $archive = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create)
            try {
                foreach ($file in $files) {
                    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                        $archive, (Resolve-Path "$out/$file").Path, "SFSE/Plugins/$file")
                }
            } finally { $archive.Dispose() }
        } finally { $stream.Dispose() }
        Write-Host "Packaged $zip"
    }
} finally {
    Pop-Location
}
