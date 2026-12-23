# android-bundle.ps1 - builds the Android app as the Play Store wants it (.aab) and signs it
# with the upload key that tools\android-key.ps1 made.
#
#   powershell -ExecutionPolicy Bypass -File tools\android-bundle.ps1
#
# Asks for the keys' password and never shows or saves it.
# The result is build\livewall-<version>.aab.
param([string]$Folder = (Join-Path $HOME 'livewall-keys'), [Security.SecureString]$Password)
$ErrorActionPreference = 'Stop'

$root = Split-Path $PSScriptRoot
$key = Join-Path $Folder 'livewall-play-upload.jks'
if (-not (Test-Path -LiteralPath $key)) { throw "$key is not there. Make it with tools\android-key.ps1." }
$jarsigner = @("$env:JAVA_HOME\bin\jarsigner.exe", "$env:ProgramFiles\Android\Android Studio\jbr\bin\jarsigner.exe") |
    Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $jarsigner) { throw 'jarsigner.exe was not found. It comes with a Java JDK.' }

Push-Location (Join-Path $root 'android')
try { & .\gradlew.bat --console=plain -q bundleRelease } finally { Pop-Location }
if ($LASTEXITCODE) { throw 'The app could not be built.' }

$h = Get-Content (Join-Path $root 'src\version.h') -Raw
$version = ('MAJOR', 'MINOR', 'PATCH' | ForEach-Object { [regex]::Match($h, "LW_VERSION_$_\s+(\d+)").Groups[1].Value }) -join '.'
New-Item -ItemType Directory -Force (Join-Path $root 'build') | Out-Null
$out = Join-Path $root "build\livewall-$version.aab"
$part = "$out.part"

if (-not $Password) { $Password = Read-Host "The keys' password" -AsSecureString }
try {
    $env:LW_KEY_PASSWORD = (New-Object Net.NetworkCredential('', $Password)).Password
    & $jarsigner -keystore $key -storepass:env LW_KEY_PASSWORD -sigalg SHA256withRSA -digestalg SHA-256 -signedjar $part (Join-Path $root 'android\app\build\outputs\bundle\release\app-release.aab') upload | Out-Null
    if ($LASTEXITCODE) { throw 'It could not be signed. Is the password right?' }
} finally {
    Remove-Item Env:LW_KEY_PASSWORD -ErrorAction SilentlyContinue
}
Move-Item -Force $part $out
Write-Host "Made $out ($((Get-Item $out).Length) bytes). Upload it in Play Console."
