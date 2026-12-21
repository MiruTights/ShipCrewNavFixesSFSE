# Fetch a pinned source archive once. The runtime never downloads or loads a decoder DLL.
$ErrorActionPreference = 'Stop'
$root = Join-Path $PSScriptRoot '../build/deps'
$src = Join-Path $root 'capstone-5.0.9/src'
if (Test-Path "$src/cs.c") { return }
New-Item -ItemType Directory -Force -Path $root | Out-Null
$file = Join-Path $root 'capstone-5.0.9.tar.gz'
Invoke-WebRequest -Uri 'https://files.pythonhosted.org/packages/39/01/6516910f546fbb996068207b9dd0229b14bc8dae223114d5e0e27d3cad11/capstone-5.0.9.tar.gz' -OutFile $file
if ((Get-FileHash $file).Hash -ne '0429af292ddc604d3c9344696807e281d5e728db029f00e6a4ea9e3bff1aac9e') {
    throw 'Invalid Capstone source archive'
}
& tar.exe -xzf $file -C $root
if ($LASTEXITCODE) { throw 'Failed to extract Capstone' }
