# b2

A cross-platform emulator of the BBC Micro, BBC Master 128, BBC Master
Compact and Olivetti PC 128 S. Use your Windows/Linux PC or macOS
computer to play your old games or develop new software.

Many thanks to [Tom Seddon](https://github.com/tom-seddon) for creating
such a wonderful BBC Micro emulator and making its source code freely
available.

## What's in this fork

This is an independent fork of [Tom Seddon's b2](https://github.com/tom-seddon/b2)
with two additions on `master`.

* **[Save states to disk](./doc/Overview.md#saving-states-to-disk).** Use
  `File` > `Save State To File...` to save a `.b2state` file and
  `File` > `Load State From File...` to resume after restarting b2.
  You can also import and export states in `Tools` > `Saved States`.
* **[GPU scanlines](./doc/Overview.md#display).** In `Tools` > `Options`,
  scroll to `Display`, enable `Scanlines` and adjust `Scanline strength`.
  The effect is off by default and only changes the emulator display.

To try these features, clone the fork with its submodules and follow the
[build instructions](./doc/Building.md). The installation links below
describe upstream releases.

```sh
git clone --recursive https://github.com/edi800/b2.git
```

## Windows

See the
[Windows installation instructions](./doc/Installing-on-Windows.md).

You can set b2 to run when you double click a disk image in the
Windows file explorer. See the
[file assocation instructions](./doc/File-Association.md).

You can also follow the [building instructions](./doc/Building.md) to
build from source.

## macOS

See the [macOS installation instructions](./doc/Installing-on-OSX.md).
**Please also revisit the installation instructions when upgrading
from a previous version!**

You can set b2 to run when you double click a disk image in the
Finder. See the
[file assocation instructions](./doc/File-Association.md).

You can also follow the [building instructions](./doc/Building.md) to
build from source.

## Linux

Follow the [building instructions](./doc/Building.md) to
build from source.

There is also a [b2 snap](https://snapcraft.io/b2), looked after by
[Alan Pope](https://github.com/popey/b2-snap/) - this is something I
approve of, but due to lack of Linux knowledge I can't provide any
support for it myself)

## libretro/RetroArch

There is a version of the core b2 emulation code available as a
libretro core: https://docs.libretro.com/library/b2/# - looked after
by [Zoltan Balogh](https://github.com/zoltanvb/b2-libretro). I can't
provide any support for this but I do approve!

Included in RetroArch, available on the Apple App Store: :
https://apps.apple.com/us/app/retroarch/id6499539433

# Documentation

See [the overview](./doc/Overview.md).

You can configure how the emulator starts up using the
[command line options](./doc/Command-Line.md).

For creating or hacking BBC software, the
[debug version](./doc/Debug-version.md) includes a range of debugging
functionality (including an integrated debugger), and a simple HTTP
API for remote control.

# Upstream project

For general b2 discussion, see [the b2 thread on Stardot](https://stardot.org.uk/forums/viewtopic.php?f=4&t=13081).
Please only report problems to [the upstream issue tracker](https://github.com/tom-seddon/b2/issues)
if you can reproduce them with upstream b2.

# Licence

## `etc`, `submodules`

Please consult folders and files for more info.

The contents of `etc` is all stuff that's freely available and
distributable, included in the repo so it's self-contained, since not
every dependency can be added as a git submodule.

## `experimental`, `src`

Copyright (C) 2016-2025 by Tom Seddon

Additional modifications (2026) by edi800:

* Saving and loading emulator states to disk
* GPU-accelerated CRT scanlines

Licence: GPL v3.

## Upstream build status

[Build status: ![status](https://ci.appveyor.com/api/projects/status/3sdnt3mh1r61h74y/branch/master?svg=true)](https://ci.appveyor.com/project/tom-seddon/b2/branch/master)

[Pre-release build status: ![status](https://ci.appveyor.com/api/projects/status/3sdnt3mh1r61h74y/branch/wip/master?svg=true)](https://ci.appveyor.com/project/tom-seddon/b2/branch/wip/master)
