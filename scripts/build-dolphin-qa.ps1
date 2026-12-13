[CmdletBinding()]
param(
    [Parameter(Mandatory)][string] $DolphinSource,
    [Parameter(Mandatory)][string] $LibretroArchive,
    [Parameter(Mandatory)][string] $OutputDirectory,
    [string] $AndroidSdk = "$env:LOCALAPPDATA/Android/Sdk"
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$revision = '66244e60306b33616efd2026ed7f4a8ca9704d46'
$archiveHash = '057AA6EE0E9038EF8C9D95394DF9EB0DE077EE0D0BF704C5BD675794E4853DBE'
$source = (Resolve-Path -LiteralPath $DolphinSource).Path
$archive = (Resolve-Path -LiteralPath $LibretroArchive).Path
if ((git -C $source rev-parse HEAD) -ne $revision) { throw "Dolphin $revision is required." }
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $archiveHash) {
    throw 'The ARM64 Libretro archive does not match the validated pilot artifact.'
}

$repo = (Resolve-Path -LiteralPath "$PSScriptRoot/..").Path
$output = (New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
$jni = (New-Item -ItemType Directory -Force -Path "$output/jni/arm64-v8a").FullName
$assets = (New-Item -ItemType Directory -Force -Path "$output/assets/wii-pilot").FullName
$include = (New-Item -ItemType Directory -Force -Path "$output/include").FullName
$ndk = Join-Path $AndroidSdk 'ndk/29.0.14206865/toolchains/llvm/prebuilt/windows-x86_64/bin'

git -C $source show "HEAD:Externals/libretro-common/include/libretro.h" |
    Set-Content -Encoding utf8NoBOM -LiteralPath "$include/libretro.h"
git -C $source archive --format=zip -o "$output/dolphin-source-data.zip" HEAD Data/Sys COPYING LICENSES
@'
from pathlib import Path
from shutil import copyfileobj
import sys
from zipfile import ZipFile, ZIP_DEFLATED

source_path, buildbot_path, jni, assets = map(Path, sys.argv[1:])
with ZipFile(buildbot_path) as core, core.open("dolphin_libretro_android.so") as source:
    with (jni / "libemuorbit_dolphin.so").open("wb") as output:
        copyfileobj(source, output)
with ZipFile(source_path) as source, ZipFile(assets / "sys.zip", "w", ZIP_DEFLATED) as sysdata:
    for entry in source.infolist():
        if entry.is_dir():
            continue
        if entry.filename.startswith("Data/Sys/"):
            sysdata.writestr(entry.filename.removeprefix("Data/Sys/"), source.read(entry))
        if entry.filename == "COPYING" or entry.filename.startswith("LICENSES/"):
            dest = assets / entry.filename
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(source.read(entry))
'@ | python -B - "$output/dolphin-source-data.zip" $archive $jni $assets
"Dolphin Libretro ($revision) - https://github.com/libretro/dolphin/tree/$revision" |
    Set-Content -Encoding utf8NoBOM -LiteralPath "$assets/SOURCE.txt"

& "$ndk/clang++.exe" --target=aarch64-linux-android26 -std=c++17 -O2 -fPIC -shared -static-libstdc++ `
    '-Wl,-z,max-page-size=16384' -Wall -Wextra "-I$include" "$repo/adapter/dolphin_session.cpp" `
    -o "$jni/libemuorbit_wii_session.so" -lEGL -lGLESv3 -llog -landroid -ldl
Write-Output "Pass -PEMUORBIT_WII_QA_JNI=$output/jni to :app:assembleWiiQa."
