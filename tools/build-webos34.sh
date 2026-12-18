#!/bin/sh
set -eu
cd "$(dirname "$0")/.."

: "${FFMPEG_SOURCE:?Set FFMPEG_SOURCE to the extracted FFmpeg 6.1.7 source directory}"
export PYTHON="${PYTHON:-python3}"
export CARGO_TARGET_ARMV7_UNKNOWN_LINUX_GNUEABI_LINKER="$PWD/tools/zig-cc-armv7.sh"
export CC_armv7_unknown_linux_gnueabi="$PWD/tools/zig-cc-armv7.sh"
export AR_armv7_unknown_linux_gnueabi="$PWD/tools/zig-ar.sh"
export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-target}"
export CARGO_PROFILE_RELEASE_STRIP=debuginfo
export RUSTFLAGS='-C target-cpu=cortex-a9 -C target-feature=-neon,-soft-float -C force-frame-pointers=yes -C link-arg=-Wl,-z,lazy --cfg octane_webos34 --check-cfg=cfg(octane_webos34)'
mkdir -p "$CARGO_TARGET_DIR"
build_path=$(cd "$CARGO_TARGET_DIR" && pwd)
ffmpeg_source=$(cd "$FFMPEG_SOURCE" && pwd)
ffmpeg_build="$build_path/ffmpeg-webos34"
project="$PWD"
mkdir -p "$ffmpeg_build"
(
    cd "$ffmpeg_build"
    if [ ! -f config.h ]; then
        "$ffmpeg_source/configure" --target-os=linux --arch=arm --enable-cross-compile \
            --cc="$project/tools/zig-cc-armv7.sh" --ar="$project/tools/zig-ar.sh" --ranlib=true --nm=nm \
            --extra-cflags="-ffile-prefix-map=$ffmpeg_source=/usr/src/ffmpeg" \
            --disable-autodetect --disable-everything --disable-programs --disable-doc --disable-debug \
            --disable-asm --disable-network --enable-static --disable-shared --disable-avdevice \
            --disable-avfilter --disable-swscale --disable-swresample --enable-demuxer=mov \
            --enable-muxer=mpegts --enable-bsf=h264_mp4toannexb --disable-stripping
        # Zig targets glibc with sysctl's symbol but has no sys/sysctl.h.
        sed -i 's/^#define HAVE_SYSCTL 1$/#define HAVE_SYSCTL 0/' config.h
    fi
    make -j"${FFMPEG_JOBS:-8}"
    "$project/tools/zig-cc-armv7.sh" -Os -I. -I"$ffmpeg_source" \
        -c "$project/tools/remux-webos34.c" -o octane-remux.o
    "$project/tools/zig-ar.sh" rcs liboctane_remux.a octane-remux.o
)
export RUSTFLAGS="$RUSTFLAGS --remap-path-prefix=$project=/usr/src/octane -L native=$ffmpeg_build -L native=$ffmpeg_build/libavformat -L native=$ffmpeg_build/libavcodec -L native=$ffmpeg_build/libavutil"
if [ -n "${CARGO_HOME:-}" ]; then
    export RUSTFLAGS="$RUSTFLAGS --remap-path-prefix=$CARGO_HOME=/usr/src/cargo"
fi
cargo build --locked --release -p ot-app --target armv7-unknown-linux-gnueabi "$@"
binary="$CARGO_TARGET_DIR/armv7-unknown-linux-gnueabi/release/octane-twitch"
if readelf -d "$binary" | grep -Eq 'BIND_NOW|Flags:.*NOW'; then
    echo 'webOS 3.4 uses glibc 2.19 and cannot load this binary with immediate binding.' >&2
    exit 1
fi
"$PYTHON" tools/mkipk.py --suffix webos34 --no-manifest \
    --ffmpeg-license "$ffmpeg_source/COPYING.LGPLv2.1" \
    "$binary" out/ipk
