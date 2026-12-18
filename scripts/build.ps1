$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $RepoRoot

if (-not $env:QTROOT) {
    $env:QTROOT = 'D:\software\dev\Qt\6.8.3\msvc2022_64'
}
if (-not (Test-Path -LiteralPath "$env:QTROOT\bin\windeployqt.exe")) {
    throw "Qt 6 MSVC x64 not found at $env:QTROOT (set `$env:QTROOT to override)"
}

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$env:VSROOT = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $env:VSROOT) {
    throw "Visual Studio C++ Build Tools (x64) not found"
}

if (-not (Test-Path -LiteralPath '.\deps\wireguard-nt\bin\amd64\wireguard.dll') -or
    -not (Test-Path -LiteralPath '.\deps\sodium\libsodium\x64\Release\v143\static\libsodium.lib')) {
    throw "Missing dependencies in deps\. Run .\scripts\fetch_deps.ps1 first."
}

New-Item -Force -ItemType Directory -Path build, dist | Out-Null

# 1. Build SquadTunnel.dll and generate SHA-256 Digest.h
& cmd /c .\scripts\compile_tunnel.cmd
if ($LASTEXITCODE -ne 0) { throw "SquadTunnel.dll build failed" }

$tunnelHash = (Get-FileHash -LiteralPath '.\dist\SquadTunnel.dll' -Algorithm SHA256).Hash.ToLowerInvariant()
Set-Content -Encoding ascii -LiteralPath '.\build\Digest.h' -Value ('#define TUNNEL_HASH "' + $tunnelHash + '"')

# 2. Copy WireGuardNT DLL, project license, and third-party license notices
Copy-Item -LiteralPath '.\deps\wireguard-nt\bin\amd64\wireguard.dll' -Destination '.\dist\wireguard.dll' -Force
Copy-Item -LiteralPath '.\deps\wireguard-nt\LICENSE.txt' -Destination '.\dist\WireGuard-LICENSE.txt' -Force
Copy-Item -LiteralPath '.\deps\libsodium-LICENSE.txt' -Destination '.\dist\libsodium-LICENSE.txt' -Force
Copy-Item -LiteralPath '.\LICENSE' -Destination '.\dist\LICENSE' -Force
Copy-Item -LiteralPath '.\COPYING.EXCEPTION' -Destination '.\dist\COPYING.EXCEPTION' -Force

# 3. Build SquadLink.exe and deploy Qt runtime
& cmd /c .\scripts\compile_ui.cmd
if ($LASTEXITCODE -ne 0) { throw "SquadLink.exe build failed" }

# 4. Copy required VC143 CRT runtime DLLs and qt.conf
$crtDir = Get-ChildItem -Path "$env:VSROOT\VC\Redist\MSVC\*\x64\Microsoft.VC143.CRT" |
          Sort-Object -Property FullName -Descending | Select-Object -First 1
foreach ($dll in @('msvcp140.dll', 'msvcp140_1.dll', 'msvcp140_2.dll', 'vcruntime140.dll', 'vcruntime140_1.dll')) {
    $srcDll = Join-Path $crtDir.FullName $dll
    if (Test-Path -LiteralPath $srcDll) {
        Copy-Item -LiteralPath $srcDll -Destination '.\dist\' -Force
    }
}
Set-Content -Encoding ascii -LiteralPath '.\dist\qt.conf' -Value "[Paths]`nPrefix=."

Write-Host "`n[OK] SquadLink built successfully: $RepoRoot\dist\SquadLink.exe"
Get-ChildItem -Path '.\dist' -File -Recurse | Sort-Object Length -Descending | Format-Table Name, Length
