$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    if (Test-Path ./build.local.ps1) { . ./build.local.ps1 }
    $xmake = if ($env:XMAKE_EXE) { $env:XMAKE_EXE } else { 'xmake' }
    & $xmake f -p windows -a x64 -m releasedbg --toolchain=msvc --vs=2026 --vs_toolset=14.44 -y
    if ($LASTEXITCODE -ne 0) { throw 'Mosher_ShipCrewNavFixes configuration failed.' }
    & $xmake build -j 4
    if ($LASTEXITCODE -ne 0) { throw 'Mosher_ShipCrewNavFixes build failed.' }
    $out = 'dist/SFSE/Plugins'
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    Copy-Item 'build/windows/x64/releasedbg/Mosher_ShipCrewNavFixes.dll','Mosher_ShipCrewNavFixes.ini' -Destination $out
    Compress-Archive -LiteralPath 'dist/SFSE' -DestinationPath 'dist/Mosher_ShipCrewNavFixes.zip' -Force
} finally {
    Pop-Location
}
