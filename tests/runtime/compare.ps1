# Run in a Visual Studio x64 developer shell after building Release.
param([Parameter(Mandatory)][string]$Game, [Parameter(Mandatory)][string]$Offsets, [switch]$Inspect)
$ErrorActionPreference = 'Stop'
$gameFile = (Resolve-Path $Game).Path
$version = (Get-Item -LiteralPath $gameFile).VersionInfo.FileVersion
if ($version -notin '1.16.244.0','1.16.236.0') { throw "Unreviewed game version $version" }
if ($version -ne '1.16.244.0' -and !$Inspect) { throw 'Use -Inspect for a read-only candidate scan' }
$file = "offsets-$($version.Replace('.', '-')).txt"
if (Test-Path -LiteralPath $Offsets -PathType Container) { $Offsets = Join-Path $Offsets $file }
$offsetFile = (Resolve-Path $Offsets).Path
if ((Split-Path $offsetFile -Leaf) -ne $file) { throw "Expected $file for $version" }
Write-Host "Runtime $version, offsets $offsetFile"
Push-Location "$PSScriptRoot/../.."
try {
    $out = 'build/tests'
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    & cl.exe /nologo /EHsc /std:c++latest /O2 /UNDEBUG /MD /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DCREW_OFFLINE_TEST /DCREW_COMPAT /DCREW_TRACE /DCREW_PROBE /DCREW_DEV /Isrc /Ibuild/deps/capstone-5.0.9/src/include "/Fo$out/" "/Fe:$out/compare.exe" tests/runtime/compare.cpp src/runtime/resolver.cpp src/runtime/providers/provider-factory.cpp src/runtime/address-validator.cpp build/windows/x64/release/crew-decoder.lib
    if ($LASTEXITCODE) { throw 'Could not compile shadow comparison' }
    if ($Inspect) {
        & "$out/compare.exe" $gameFile $offsetFile --inspect
    } else {
        & "$out/compare.exe" $gameFile $offsetFile
    }
    if ($LASTEXITCODE) { throw 'Runtime compatibility comparison failed' }
    if (!$Inspect) {
        $fileName = 'Mosher_ShipCrewNavFixes_CompatibilityProbe.log'
        foreach ($case in @('compatibility', 'compatibility/incomplete')) {
            $lines = Get-Content -LiteralPath "$out/$case/$fileName"
            $expected = if ($case -eq 'compatibility') { 'AllChecksMatched' } else { 'Incomplete' }
            foreach ($line in @('Build=CompatibilityProbe', 'Hooks=NotInstalled',
                                  'GameplayCompatibility=NotCertified', "ScanOutcome=$expected")) {
                if ($lines -notcontains $line) { throw "$case missing $line" }
            }
        }
        Write-Host 'PASS standalone report format for complete and partial scans'
    }
} finally { Pop-Location }
