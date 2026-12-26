# Run on Windows with PowerShell 7+, JDK 21 and Android SDK Build Tools.
# Release secrets stay on the signing machine. CI packages have a temporary certificate.
param(
  [Parameter(Mandatory)][string]$InputDirectory,
  [Parameter(Mandatory)][string]$Destination,
  [Parameter(Mandatory)][string]$BuildTools,
  [string]$JavaHome = $env:JAVA_HOME,
  [switch]$Initialize
)
$ErrorActionPreference = 'Stop'
$keys = Join-Path $env:LOCALAPPDATA 'LumimTV-Signing'
$ks = Join-Path $keys 'lumim-release.p12'
$pw = Join-Path $keys 'pass.dpapi'
$java = Join-Path $JavaHome 'bin/java.exe'
$keytool = Join-Path $JavaHome 'bin/keytool.exe'
$signer = Join-Path $BuildTools 'lib/apksigner.jar'
foreach ($path in @($java,$keytool,$signer)) {
  if (!(Test-Path -LiteralPath $path)) { throw "Missing $path" }
}
try {
  if ($Initialize) {
    if (Test-Path -LiteralPath $keys) { throw 'Signing directory exists. Never replace the release key.' }
    New-Item -ItemType Directory -Path $keys | Out-Null
    $env:LUMIM_STORE = [Convert]::ToBase64String([Security.Cryptography.RandomNumberGenerator]::GetBytes(36))
    ConvertTo-SecureString $env:LUMIM_STORE -AsPlainText -Force | ConvertFrom-SecureString | Set-Content $pw
    & $keytool -genkeypair -alias lumimtv -keyalg RSA -keysize 4096 -validity 18250 -dname 'CN=Lumim TV' -keystore $ks -storetype PKCS12 -storepass:env LUMIM_STORE
    if ($LASTEXITCODE) { throw 'Key creation failed' }
    return
  }
  $env:LUMIM_STORE = ConvertTo-SecureString (Get-Content $pw -Raw).Trim() | ConvertFrom-SecureString -AsPlainText
  $version = (Get-Content "$PSScriptRoot/../../VERSION" -Raw).Trim()
  $cert = (Get-Content "$PSScriptRoot/../../packaging/android/release-cert.sha256" -Raw).Trim()
  New-Item -ItemType Directory -Path $Destination -Force | Out-Null
  foreach ($kind in 'android','android-arm64','android-armv7') {
    $name = "io.github.sllinter.lumimtv_${version}_$kind.apk"
    $src = Join-Path $InputDirectory $name
    $out = Join-Path $Destination $name
    & $java -jar $signer sign --ks $ks --ks-key-alias lumimtv --ks-pass env:LUMIM_STORE --v4-signing-enabled false --out $out $src
    if ($LASTEXITCODE) { throw "Signing failed for $name" }
    $report = & $java -jar $signer verify --print-certs $out
    if ($LASTEXITCODE -or !($report -match "certificate SHA-256 digest: $cert$")) { throw "Wrong certificate for $name" }
    Write-Output "Verified $name"
  }
} finally {
  Remove-Item Env:LUMIM_STORE -ErrorAction SilentlyContinue
}
