[CmdletBinding()]
param(
    [ValidateSet('Release', 'Dev', 'ReleaseProbe', 'All')]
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
        $probe = $variant -eq 'ReleaseProbe'
        $switch = if ($probe) { 'y' } else { 'n' }
        $buildDir = if ($probe) { 'build/probe' } else { 'build' }
        $dev = $variant -eq 'Dev'
        $profile = if ($dev) { 'releasedbg' } else { 'release' }
        & $xmake f -p windows -a x64 -m $profile -o $buildDir "--crew_probe=$switch" --toolchain=msvc --vs=2026 --vs_toolset=14.44 -y
        if ($LASTEXITCODE) { throw "$variant configuration failed." }
        & $xmake build -j 4
        if ($LASTEXITCODE) { throw "$variant build failed." }

        $dll = "$buildDir/windows/x64/$profile/$name.dll"
        $ini = if ($dev) { 'config/dev.ini' } else { 'config/release.ini' }
        # Refuse stale or swapped artifacts, including a Dev DLL packaged as Release.
        $bytes = [IO.File]::ReadAllBytes((Resolve-Path $dll).Path)
        $ascii = [Text.Encoding]::ASCII.GetString($bytes)
        $wide = [Text.Encoding]::Unicode.GetString($bytes)
        foreach ($symbol in 'SFSEPlugin_Load', 'SFSEPlugin_Version') {
            if (!$ascii.Contains($symbol)) { throw "Missing $symbol in $dll" }
        }
        if ($ascii.Contains('PROBE_READY') -ne $probe) { throw "$variant probe mismatch." }
        if (!$wide.Contains('RecoverEmbeddedActors') -or
            !(Select-String -LiteralPath $ini -Pattern '^RecoverEmbeddedActors=[01]$' -Quiet)) {
            throw "$variant missing embedded recovery setting."
        }
        if (!$dev -and ($ascii.Contains('EMBED_') -or $ascii.Contains('STUCK_START') -or $ascii.Contains('CrewNav79'))) {
            throw "$variant contains Dev diagnostics."
        }
        foreach ($key in @('RepairWalkableSurfaces', 'IndexRepairedSurfaces', 'CorrectSurfaceStart', 'CorrectSurfaceGoal')) {
            if (!$wide.Contains($key) -or !(Select-String -LiteralPath $ini -Pattern "^$key=[01]$" -Quiet)) {
                throw "$variant missing surface setting $key."
            }
        }
        $devKeys = @(
            'RepairBeforeComponents', 'CorrectDisplacedFullGoal',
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

        $out = "dist/$variant/SFSE/Plugins"
        New-Item -ItemType Directory -Force -Path $out | Out-Null
        Copy-Item -LiteralPath $dll -Destination "$out/$name.dll" -Force
        Copy-Item -LiteralPath $ini -Destination "$out/$name.ini" -Force
        # Allowlist package contents even if a previous build left other files.
        $zip = Join-Path $PSScriptRoot "dist/$name-$variant.zip"
        $stream = [IO.File]::Create($zip)
        try {
            $archive = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create)
            try {
                foreach ($file in "$name.dll", "$name.ini") {
                    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                        $archive, (Resolve-Path "$out/$file").Path, "SFSE/Plugins/$file")
                }
                foreach ($license in 'LICENSE.TXT', 'LICENSE_LLVM.TXT') {
                    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                        $archive, (Resolve-Path "build/deps/capstone-5.0.9/src/$license").Path, "licenses/Capstone/$license")
                }
            } finally { $archive.Dispose() }
        } finally { $stream.Dispose() }
        Write-Host "Packaged $zip"
    }
} finally {
    Pop-Location
}
