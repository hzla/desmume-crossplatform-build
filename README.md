# DeSmuME
[![AppVeyor CI Build Status](https://ci.appveyor.com/api/projects/status/abfd7jm09wnmxyvu?svg=true)](https://ci.appveyor.com/project/zeromus/desmume)

DeSmuME is a Nintendo DS emulator.

http://desmume.org/download

## Linux build quickstart

These commands build the GTK Linux frontend with Meson. The resulting binary
matches the machine you build on: x86_64 Linux produces an x86_64 binary, while
ARM64/aarch64 Linux produces an ARM64 binary.

### Ubuntu/Debian

```sh
sudo apt update
sudo apt install -y \
  build-essential git meson ninja-build pkg-config \
  libgtk-3-dev libsdl2-dev libglib2.0-dev \
  libpcap-dev zlib1g-dev libx11-dev libasound2-dev

cd desmume/src/frontend/posix
meson setup build --buildtype=release
ninja -C build
./build/gtk/desmume
```

### Arch Linux

```sh
sudo pacman -Syu --needed \
  base-devel git meson ninja pkgconf \
  gtk3 sdl2 glib2 libpcap zlib libx11 alsa-lib

cd desmume/src/frontend/posix
meson setup build --buildtype=release
ninja -C build
./build/gtk/desmume
```

For a distributable Linux build, build on the oldest distro version you want to
support. A binary built on a newer rolling-release system may require newer
runtime libraries than older user systems have installed.
