$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $RepoRoot

New-Item -ItemType Directory -Force -Path deps | Out-Null

function Confirm-Download([string]$Url, [string]$Path, [string]$ExpectedSha256) {
    if (!(Test-Path -LiteralPath $Path)) {
        curl.exe -fsSL --retry 2 --max-time 360 $Url -o $Path
        if ($LASTEXITCODE -ne 0) { throw "Download failed: $Path" }
    }
    $actual = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
    if ($actual -ne $ExpectedSha256) { throw "SHA-256 mismatch for $Path (got $actual)" }
}

Confirm-Download 'https://download.wireguard.com/wireguard-nt/wireguard-nt-1.1.zip' `
                 'deps\wireguard-nt-1.1.zip' `
                 'DCEB30A9BC4BE48CCE0F74160FC88A585A2C2627366E8F846FC6658F9038DACE'

Confirm-Download 'https://download.libsodium.org/libsodium/releases/libsodium-1.0.22-msvc.zip' `
                 'deps\libsodium-1.0.22-msvc.zip' `
                 '3E03A726FAC4BC09CB61D8F29D658EF7A5ECA0811DE59082130414F7CA2E4279'

Confirm-Download 'https://raw.githubusercontent.com/jedisct1/libsodium/1.0.22-RELEASE/LICENSE' `
                 'deps\libsodium-LICENSE.txt' `
                 '508A76D186356C0DD807A670EF510964F8724557024796A2C426C6C0E19AB683'

if (!(Test-Path -LiteralPath '.\deps\wireguard-nt')) {
    Expand-Archive -LiteralPath '.\deps\wireguard-nt-1.1.zip' -DestinationPath '.\deps'
}
if (!(Test-Path -LiteralPath '.\deps\sodium')) {
    Expand-Archive -LiteralPath '.\deps\libsodium-1.0.22-msvc.zip' -DestinationPath '.\deps\sodium'
}

Write-Host "[OK] Dependencies verified in $RepoRoot\deps"
