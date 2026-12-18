# Fusion - Experimental 005

Fusion is an experimental PS5 emulator for Windows x64 derived from KytyPS5 and Kyty. This preview targets a single revision of Marvel's Wolverine, PPSA03671 version 01.001.005. Compatibility with other games or versions is untested.

**[Download Windows x64](release/Fusion-005-Windows.zip)** - [Matching source](release/Fusion-005-Source.zip) - [SHA-256](release/SHA256SUMS.txt) - [Release notes](release/RELEASE.md)

## Before you start

You need your own compatible game installation, an x86-64-v3 CPU, Vulkan, the Visual C++ x64 runtime, Python 3.11 or later with Tk on PATH, a controller and a 4K display. Use a writable NTFS folder with permission to create symbolic links. Allow at least 12 GiB of free space plus room for backups. The Windows executable is unsigned.

1. Verify the ZIP against the checksums. Extract it to a new folder separate from the game and any older Fusion installation.
2. Open **PlayFusion.cmd**, choose **First-Time Setup** and select your local **eboot.bin**. Keep the game windows open and let the automated sequence run without controller input.
3. After setup succeeds, use **Quick Launch**. Exit normally to save locally learned data. Back up your saves before testing.

Read the [setup guide](distribution/START.md) for cache verification and recovery. No game, firmware, keys, saves or developer cache are included.

## What to expect

Fusion reconstructs a 3840 x 2160 output from 1664 x 936 and uses 2x frame generation when possible. Generated frames contribute to output FPS. Input and game updates still depend on native frames.

| Take 005 development showcase | Result |
| --- | ---: |
| Native average | 20.25 FPS |
| Output average | 39.30 FPS |
| Native 1% low | 4.58 FPS |
| Recorded duration | 12 min 46 s |

The showcase used an i9-9900K, RTX 3080 Ti and a mature private cache with a separate recording executable. **First-time setup has not been validated to completion on this release.** Initial discovery can stall for long periods. Revisiting scenes may reduce compilation pauses. New areas can still stutter or freeze. No minimum performance is promised.

## Development and attribution

See [build instructions](BUILDING.md), [upstream history and credits](UPSTREAM.md), [licence](LICENSE), [notices](NOTICE.md) and [third-party terms](LICENSES). Fusion is independent of Sony, Marvel and Insomniac Games.

When reporting an issue, include your GPU, driver version, CPU, setup stage and redacted error text. Keep game files, caches, dumps, save data and personal paths out of reports.
