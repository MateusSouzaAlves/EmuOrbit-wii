[CmdletBinding()]
param(
    [Parameter(Mandatory)][string] $Ndk,
    [string] $BuildDirectory = (Join-Path $PSScriptRoot '../build/dolphin-android'),
    [string] $CMake = 'cmake',
    [string] $Ninja = 'ninja',
    [ValidateRange(1, 64)][int] $Jobs = 4
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$revision = '66244e60306b33616efd2026ed7f4a8ca9704d46'
$dolphin = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../dolphin')).Path
$ndkRoot = (Resolve-Path -LiteralPath $Ndk).Path
if ((git -C $dolphin rev-parse HEAD) -ne $revision) {
    throw "Dolphin $revision is required."
}
$submodules = @(git -C $dolphin submodule status --recursive)
if (!$submodules.Count -or ($submodules | Where-Object { ! $_.StartsWith(' ') })) {
    throw 'Run git submodule update --init --recursive to restore the pinned dependencies.'
}
$ndkVersion = Get-Content -LiteralPath (Join-Path $ndkRoot 'source.properties')
if (!($ndkVersion -match '^Pkg.Revision\s*=\s*29\.0\.14206865\s*$')) {
    throw 'Android NDK 29.0.14206865 is required.'
}

$build = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BuildDirectory)
& $CMake -S $dolphin -B $build -G Ninja "-DCMAKE_MAKE_PROGRAM=$Ninja" `
    -DCMAKE_BUILD_TYPE=Release -DLIBRETRO=ON -DENABLE_LTO=ON `
    '-DANDROID_ABI=arm64-v8a' '-DANDROID_PLATFORM=android-21' '-DANDROID_STL=c++_static' `
    "-DCMAKE_TOOLCHAIN_FILE=$ndkRoot/build/cmake/android.toolchain.cmake"
& $CMake --build $build --config Release --target dolphin_libretro --parallel $Jobs

$core = @(Get-ChildItem -LiteralPath $build -Recurse -File -Filter 'dolphin_libretro_android.so')
if ($core.Count -ne 1) { throw 'Expected one Dolphin Libretro Android library.' }
$hostTag = if ($IsWindows) { 'windows-x86_64' } elseif ($IsLinux) { 'linux-x86_64' } else { 'darwin-x86_64' }
$suffix = if ($IsWindows) { '.exe' } else { '' }
$strip = Join-Path $ndkRoot "toolchains/llvm/prebuilt/$hostTag/bin/llvm-strip$suffix"
$output = Join-Path $build 'libemuorbit_dolphin.so'
Copy-Item -LiteralPath $core[0].FullName -Destination $output
& $strip $output
Get-FileHash -LiteralPath $output -Algorithm SHA256
