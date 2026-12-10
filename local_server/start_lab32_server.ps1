$ErrorActionPreference = 'Stop'
$labPython = Join-Path $PSScriptRoot '.venv\Scripts\python.exe'
$labAppDirectory = Join-Path $PSScriptRoot 'MLES_server_app'
& $labPython -m uvicorn lab32_app:app --app-dir $labAppDirectory --host 0.0.0.0 --port 5000
