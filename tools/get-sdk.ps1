# Fetches the Xbox XBE Recomp SDK into sdk\ at the commit this port was built on and applies patches\sdk.patch,
# the changes this port makes to it. build.bat runs this when sdk\ is missing.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$sdk = Join-Path $root 'sdk'
$commit = '4a07436b53b8b7ce2a9b06b0f06f6f14fdf48294'
if (Test-Path (Join-Path $sdk 'cmake\XbeRecomp.cmake')) { 'sdk\ is already there'; exit 0 }
git clone -c core.autocrlf=false https://github.com/TGP482/XboxXBE-Recomp.git $sdk
if ($LASTEXITCODE) { throw 'could not clone the SDK' }
git -C $sdk checkout --quiet $commit
if ($LASTEXITCODE) { throw "the SDK has no commit $commit" }
git -C $sdk apply --whitespace=nowarn (Join-Path $root 'patches\sdk.patch')
if ($LASTEXITCODE) { throw 'patches\sdk.patch did not apply' }
"SDK ready in $sdk"
