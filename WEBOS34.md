# Octane for Twitch on webOS 3.4

This unofficial port is based on Octane for Twitch v0.5.0. It targets the 32-bit LG 60UH6550 with webOS 3.4.3. Its app ID is `io.github.andreswhr.octane.twitch`.

The legacy build uses lazy ELF binding for glibc 2.19. On the TV's kernel and app sandbox, the Rust RNG dependencies can fall back to the kernel's `/dev/urandom` after checking the kernel's entropy counter. The app feeds its live H.264/AAC stream to the webOS player as MPEG-TS over loopback. The linked FFmpeg remuxer changes the container without re-encoding. The legacy ACB interface attaches the hardware decoder to the fullscreen display. VOD and clip playback use the upstream media source path.

## Build

Install Rust 1.93.1 with the `armv7-unknown-linux-gnueabi` target, Python with `ziglang==0.13.0`, GNU Make, and binutils. Extract the [FFmpeg 6.1.7 source archive](https://ffmpeg.org/releases/ffmpeg-6.1.7.tar.xz) and set `FFMPEG_SOURCE` to its directory. Build from this checkout.

```sh
FFMPEG_SOURCE=/path/to/ffmpeg-6.1.7 tools/build-webos34.sh
```

Install `out/ipk/io.github.andreswhr.octane.twitch_0.5.0_arm-webos34.ipk` through Device Manager. The package retains the upstream app ID and can replace the upstream build. The upstream package can likewise replace this port if installed as an update.

## FFmpeg source and relinking

The port statically links FFmpeg 6.1.7 under LGPL 2.1 or later. The release includes the exact FFmpeg source archive and its upstream signature. FFmpeg 6.1.7 archive SHA-256 is `bda602e66efa78163a8c6d3280b984f75e680d6fe4d521761fa8d72c816e2e08`. The Octane source includes the adapter in `tools/remux-webos34.c` and the FFmpeg configure flags and generated configuration adjustment in `tools/build-webos34.sh`. The IPK includes both license texts.

To rebuild and relink with a modified, compatible FFmpeg source tree, run the same build command with `FFMPEG_SOURCE` pointing at that tree and a fresh `CARGO_TARGET_DIR`. The script builds the FFmpeg archives, relinks Octane, and packages the resulting IPK.

```sh
FFMPEG_SOURCE=/path/to/modified-ffmpeg CARGO_TARGET_DIR=target-relinked tools/build-webos34.sh
```

## Device verification

On the LG 60UH6550, the port decoded a live Twitch stream at 1664 × 936 and 60 fps. Moving video was confirmed on the TV screen. The run was muted. Audio, VOD, and clips were outside the verification run.
