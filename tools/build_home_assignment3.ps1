param([string]$PythonExecutable = '', [string]$BuildDirectory = '')
$ErrorActionPreference = 'Stop'
$haRoot = Split-Path $PSScriptRoot -Parent
$haPython = if ($PythonExecutable) { $PythonExecutable } else { Join-Path $haRoot '.venv\Scripts\python.exe' }
$haSdk = Join-Path $env:USERPROFILE '.pico-sdk'
$haCmake = Join-Path $haSdk 'cmake\v4.3.4\bin\cmake.exe'
$haSource = Join-Path $haRoot 'lcd'
$haBuild = if ($BuildDirectory) { [System.IO.Path]::GetFullPath($BuildDirectory) } else { Join-Path $haSource 'build' }
$env:PICO_SDK_PATH = Join-Path $haSdk 'sdk\2.2.0'
$env:PICO_TOOLCHAIN_PATH = Join-Path $haSdk 'toolchain\14_2_Rel1\bin'
& $haCmake -S $haSource -B $haBuild -G Ninja "-DCMAKE_MAKE_PROGRAM=$haSdk/ninja/v1.13.2/ninja.exe" "-DPython3_EXECUTABLE=$haPython" "-DLAB_PIOASM_EXECUTABLE=$haSdk/tools/2.3.1/pioasm/pioasm.exe" "-Dpicotool_DIR=$haSdk/picotool/2.2.0/picotool"
if ($LASTEXITCODE -ne 0) { throw 'Home assignment 3 configure failed' }
& $haPython (Join-Path $PSScriptRoot 'prepare_lab32_pio_headers.py') $haBuild
if ($LASTEXITCODE -ne 0) { throw 'PIO header preparation failed' }
& $haCmake --build $haBuild --target application1 application2 digit_recognition_test letter_recognition_test -j 8
if ($LASTEXITCODE -ne 0) { throw 'Home assignment 3 build failed' }
& $haPython (Join-Path $haSource 'combine_uf2.py') $haBuild
if ($LASTEXITCODE -ne 0) { throw 'UF2 combination failed' }
