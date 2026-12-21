$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    $out = 'build/tests'
    New-Item -ItemType Directory -Path $out -Force | Out-Null
    foreach ($case in Get-ChildItem tests -Filter *.cpp) {
        $exe = Join-Path $out ($case.BaseName + '.exe')
        $sources = @($case.FullName)
        if ($case.BaseName -eq 'load-error') { $sources = @('/DCREW_OFFLINE_TEST', 'src/runtime/library.cpp') + $sources }
        if ($case.BaseName -eq 'seam-weld-test') { $sources += 'src/mesh/seam-weld.cpp' }
        & cl.exe /nologo /std:c++latest /EHsc /MT /O2 /UNDEBUG /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Isrc "/Fo$out/" "/Fe:$exe" @sources
        if ($LASTEXITCODE -ne 0) { throw "Compilation failed for $case" }
        & $exe
        if ($LASTEXITCODE -ne 0) { throw "Test failed for $case" }
    }
} finally {
    Pop-Location
}

