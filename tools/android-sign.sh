#!/bin/bash
# Signs the Android app: tools/android-sign.sh <unsigned.apk> <signed.apk>
# From the environment: KEYSTORE (the key file as base64), PASSWORD, and
# ANDROID_HOME. The key is written to a private folder and deleted at the end.
set -euo pipefail
umask 077
tools=$ANDROID_HOME/build-tools/36.1.0
key=$(mktemp -d)
trap 'rm -rf "$key"' EXIT
export PASSWORD=${PASSWORD//[[:space:]]/} # a line break pasted along with it; android-key.ps1 allows no spaces in a password
base64 -d <<< "$KEYSTORE" > "$key/key.jks"
java -jar "$tools/lib/apksigner.jar" sign --ks "$key/key.jks" --ks-pass env:PASSWORD --out "$2" "$1"
java -jar "$tools/lib/apksigner.jar" verify --print-certs "$2"
rm -f "$2.idsig" # only for installing over a cable
