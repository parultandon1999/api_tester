# Optional Authenticode Code-Signing Script for API Tester
# Usage (once you have an OV/EV code-signing certificate .pfx + Windows SDK signtool.exe):
#   .\sign.ps1 -PfxPath "C:\path\to\codesign.pfx" -PfxPassword "your-password"
#
# Also signs the installer after rebuilding with ISCC.exe.

param(
    [Parameter(Mandatory=$true)][string]$PfxPath,
    [Parameter(Mandatory=$true)][string]$PfxPassword,
    [string]$TimestampUrl = "http://timestamp.digicert.com"
)

$ErrorActionPreference = 'Stop'

$signtool = Get-Command signtool.exe -ErrorAction SilentlyContinue
if (-not $signtool) {
    $candidates = Get-ChildItem "C:\Program Files (x86)\Windows Kits\10\bin" -Recurse -Filter signtool.exe -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match '\\x64\\signtool\.exe$' } |
        Sort-Object FullName -Descending |
        Select-Object -First 1
    if ($candidates) { $signtool = $candidates.FullName }
} else {
    $signtool = $signtool.Source
}

if (-not $signtool) {
    throw "signtool.exe not found. Install the Windows 10/11 SDK (Signing Tools for Desktop Apps)."
}

$distExe = "d:\repair_apps\api_tester\cpp\dist\APITester.exe"
$setupExe = "d:\repair_apps\api_tester\cpp\installer\API-Tester-Setup-4.0.exe"

Write-Host "Signing $distExe ..."
& $signtool sign /f $PfxPath /p $PfxPassword /fd SHA256 /tr $TimestampUrl /td SHA256 /d "API Tester" $distExe
if ($LASTEXITCODE -ne 0) { throw "Failed to sign $distExe" }

Write-Host "Rebuilding installer with signed APITester.exe ..."
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" "d:\repair_apps\api_tester\cpp\installer\APITester.iss"
if ($LASTEXITCODE -ne 0) { throw "ISCC build failed" }

Write-Host "Signing $setupExe ..."
& $signtool sign /f $PfxPath /p $PfxPassword /fd SHA256 /tr $TimestampUrl /td SHA256 /d "API Tester Setup" $setupExe
if ($LASTEXITCODE -ne 0) { throw "Failed to sign $setupExe" }

Write-Host "Verifying signatures ..."
& $signtool verify /pa $distExe
& $signtool verify /pa $setupExe
Write-Host "ALL_SIGNED_OK"
