# Start the installed Windows build on a CI machine and see that it works:
# the engine answers by itself, then the program opens its window, starts the
# engine that came with it, connects with the token and reads the modes and
# settings (the program's --smoke). Its own settings folder and port, so no
# real settings and no radio. Usage: smoke-windows.ps1 <program folder>
param([string]$Dir)
$ErrorActionPreference = 'Stop'

$work = Join-Path $env:RUNNER_TEMP ("sd-smoke-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $work | Out-Null

# The engine alone: it must load with no DLL beside it.
$version = & "$Dir\engine\simpledigi-engine.exe" --version
if ($LASTEXITCODE -ne 0) { throw "the engine did not start (exit code $LASTEXITCODE)" }
Write-Host $version

$app = Start-Process -FilePath "$Dir\SimpleDigi.exe" -WorkingDirectory $Dir -PassThru `
    -ArgumentList '--smoke', '--config', "`"$work\engine.json`"", '--port', '52877' `
    -RedirectStandardOutput "$work\out.log" -RedirectStandardError "$work\err.log"
if (-not $app.WaitForExit(90000)) {
    # Closed as the operator would first (the program asks its engine to
    # quit, and the engine unkeys); by force only what is left after that.
    $app.CloseMainWindow() | Out-Null
    if (-not $app.WaitForExit(10000)) { Stop-Process -Id $app.Id -Force }
    Get-Process simpledigi-engine -ErrorAction SilentlyContinue | Wait-Process -Timeout 5 -ErrorAction SilentlyContinue
    Get-Process simpledigi-engine -ErrorAction SilentlyContinue | Stop-Process -Force
    Get-Content "$work\engine.log" -ErrorAction SilentlyContinue
    throw 'SimpleDigi did not finish its smoke test in 90 seconds'
}
Get-Content "$work\out.log", "$work\err.log" -ErrorAction SilentlyContinue
if ($app.ExitCode -ne 0) {
    Get-Content "$work\engine.log" -ErrorAction SilentlyContinue
    throw "smoke test failed (exit code $($app.ExitCode))"
}
if (Get-Process simpledigi-engine -ErrorAction SilentlyContinue) { throw 'the engine was left running after the program closed' }
Write-Host 'smoke test passed'
