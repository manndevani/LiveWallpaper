# android-key.ps1 - makes the two keys of the Android app (docs/ANDROID.md, "The signing key").
#
#   powershell -ExecutionPolicy Bypass -File tools\android-key.ps1
#
#   livewall-android.jks      signs the app people install. It can't be replaced.
#   livewall-play-upload.jks  signs what is sent to the Play Store. Google can reset it.
#
# Asks for one new password for both and never shows or saves it. The keys go
# into a folder outside the repository; keys that exist are never overwritten.
# Then, if wanted, it copies the first key as text for GitHub's secret.
param([string]$Folder = (Join-Path $HOME 'livewall-keys'), [Security.SecureString]$Password)
$ErrorActionPreference = 'Stop'

$keys = @(
    @{ File = 'livewall-android.jks'; Alias = 'livewall' }
    @{ File = 'livewall-play-upload.jks'; Alias = 'upload' }
)
$keytool = @("$env:JAVA_HOME\bin\keytool.exe", "$env:ProgramFiles\Android\Android Studio\jbr\bin\keytool.exe") |
    Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $keytool) { throw 'keytool.exe was not found. It comes with Android Studio.' }
foreach ($k in $keys) {
    $k.Path = Join-Path $Folder $k.File
    if (Test-Path -LiteralPath $k.Path) { throw "$($k.Path) exists already. Nothing was changed." }
}

function Read-Plain([Security.SecureString]$s) { (New-Object Net.NetworkCredential('', $s)).Password }

$ask = -not $Password
if ($ask) {
    Write-Host 'Choose a new password for the keys, at least 12 characters: letters, digits and simple signs.'
    Write-Host 'Save it in your password manager first. Without it the keys are useless.'
    $Password = Read-Host 'New password' -AsSecureString
    if ((Read-Plain $Password) -cne (Read-Plain (Read-Host 'The same again' -AsSecureString))) { throw 'The two passwords differ. Nothing was made.' }
}
if ((Read-Plain $Password) -notmatch '^[\x21-\x7e]{12,}$') { throw 'Use at least 12 characters, without spaces or accents. Nothing was made.' }

New-Item -ItemType Directory -Force $Folder | Out-Null
try {
    $env:LW_KEY_PASSWORD = Read-Plain $Password # not on the command line, where other programs could read it
    foreach ($k in $keys) {
        & $keytool -genkeypair -keystore $k.Path -storetype PKCS12 -alias $k.Alias -keyalg RSA -keysize 4096 -validity 10950 -dname 'CN=livewall' -storepass:env LW_KEY_PASSWORD
        if ($LASTEXITCODE) { throw "$($k.File) could not be made." }
        $print = & $keytool -list -v -keystore $k.Path -storepass:env LW_KEY_PASSWORD | Select-String 'SHA256: *(\S+)' | Select-Object -First 1
        if (-not $print) { throw "$($k.File) could not be read back." }
        Write-Host "Made $($k.Path)"
        Write-Host "  fingerprint (not secret): $($print.Matches[0].Groups[1].Value)"
    }
} finally { Remove-Item Env:LW_KEY_PASSWORD -ErrorAction SilentlyContinue }

Write-Host ''
Write-Host "Now copy the folder $Folder to a second safe place, such as a USB stick."
if ($ask -and (Read-Host 'Copy the first key as text, to paste as the GitHub secret ANDROID_KEYSTORE? (y/n)') -eq 'y') {
    [Convert]::ToBase64String([IO.File]::ReadAllBytes($keys[0].Path)) | Set-Clipboard
    Write-Host 'Copied. Now go to your BROWSER and paste it into the Secret box there, not here.'
    Write-Host 'When GitHub has it, press Enter here. That clears the clipboard.'
    do { $key = [Console]::ReadKey($true) } until ($key.Key -eq 'Enter') # hidden: a key pasted here by mistake is not shown
    Set-Clipboard -Value ' '
}
