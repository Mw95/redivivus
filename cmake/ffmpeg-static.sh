#!/bin/sh
# Builds FFmpeg as static libraries for the iOS app's Bink and Smacker videos
# (docs/building-ios.md, docs/ios-port-plan.md phase 6): only those decoders and demuxers, LGPL
# (no --enable-gpl, no --enable-nonfree), no programs, no network, nothing autodetected.
#
#   cmake/ios-ffmpeg.sh <ffmpeg source dir> <iphoneos|iphonesimulator|host> <install prefix>
#
# then configure the iOS build with -DREDIVIVUS_IOS_FFMPEG=<install prefix>. "host" builds the
# same set for the machine it runs on, to check the flags without a Mac.
# Tested with FFmpeg 6.1.1 (https://ffmpeg.org/releases/ffmpeg-6.1.1.tar.xz, sha256
# 8684f4b00f94b85461884c3719382f1261f0d9eb3d59640a1f4ac0873616f968).
#
# The app then carries FFmpeg linked in. The LGPL asks that a user can relink it with another
# FFmpeg: the object files and this script are what that takes, and a personal build made from
# this tree has them.
set -eu
src=$(cd "$1" && pwd)
platform=$2
prefix=$3
mkdir -p "$prefix"
prefix=$(cd "$prefix" && pwd)
build="$prefix/build"
rm -rf "$build"
mkdir -p "$build"

set -- \
    --prefix="$prefix" \
    --disable-everything --disable-autodetect --disable-programs --disable-doc --disable-network \
    --disable-avdevice --disable-avfilter --disable-postproc \
    --enable-static --disable-shared --enable-pic \
    --enable-avcodec --enable-avformat --enable-avutil --enable-swscale --enable-swresample \
    --enable-decoder=bink,binkaudio_rdft,binkaudio_dct,smacker,smackaud \
    --enable-demuxer=bink,smacker \
    --enable-protocol=file

case "$platform" in
iphoneos | iphonesimulator)
    sdk=$(xcrun --sdk "$platform" --show-sdk-path)
    cc="$(xcrun --sdk "$platform" --find clang)"
    if [ "$platform" = iphoneos ]; then
        min=-miphoneos-version-min=16.0
    else
        min=-mios-simulator-version-min=16.0
    fi
    set -- "$@" --enable-cross-compile --target-os=darwin --arch=arm64 --cc="$cc" --sysroot="$sdk" \
        --extra-cflags="-arch arm64 $min" --extra-ldflags="-arch arm64 $min"
    ;;
android)
    ndk=${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}
    if [ -z "$ndk" ] || [ ! -d "$ndk/toolchains/llvm/prebuilt" ]; then
        echo "$0: set ANDROID_NDK_HOME to the Android NDK" >&2
        exit 2
    fi
    bin=$(echo "$ndk"/toolchains/llvm/prebuilt/*/bin)
    api=28
    # The objects go into libmain.so: position independent, and aligned for 16 KB pages.
    set -- "$@" --enable-cross-compile --target-os=android --arch=aarch64 \
        --cc="$bin/aarch64-linux-android$api-clang" --cxx="$bin/aarch64-linux-android$api-clang++" \
        --ar="$bin/llvm-ar" --nm="$bin/llvm-nm" --ranlib="$bin/llvm-ranlib" --strip="$bin/llvm-strip" \
        --sysroot="$bin/../sysroot" --extra-ldflags="-Wl,-z,max-page-size=16384"
    ;;
host) ;;
*)
    echo "usage: $0 <ffmpeg source> <iphoneos|iphonesimulator|android|host> <prefix>" >&2
    exit 2
    ;;
esac

cd "$build"
"$src/configure" "$@"
make -j"$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"
make install
rm -rf "$build"
echo "FFmpeg for $platform in $prefix (include/, lib/*.a)"
