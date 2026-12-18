# Fusion Experimental 005

Fusion is an experimental PS5 emulator for Windows x64 derived from KytyPS5 and Kyty. This preview targets **Marvel's Wolverine, PPSA03671 version 01.001.005**. Other versions and games are untested.

## Choose one download

| I want to... | Download | Launcher after extraction |
| --- | --- | --- |
| Play on Windows without compiling | **[Fusion-005-Windows.zip](https://github.com/Bagernips/Fusion-Experimental/raw/refs/heads/main/release/Fusion-005-Windows.zip)** | `Fusion\PlayFusion.cmd` |
| Build Fusion from source | [Fusion-005-Source.zip](https://github.com/Bagernips/Fusion-Experimental/raw/refs/heads/main/release/Fusion-005-Source.zip) | Run `Fusion\Build.cmd` first, then `Fusion\build\PlayFusion.cmd` |

> **Downloaded `Fusion-Experimental-main.zip` using Code > Download ZIP?** You have the whole repository. Extract it, open `Fusion-Experimental-main\release`, then extract **`Fusion-005-Windows.zip`** into a new folder. Open the inner `Fusion` folder. You should see `PlayFusion.cmd` beside `Fusion.exe`. The script under `distribution` is a build template.

[SHA-256 checksums](release/SHA256SUMS.txt) · [Setup and recovery](distribution/START.md) · [Release notes](release/RELEASE.md)

Before extracting either individual ZIP, check its SHA-256 against the matching line in the checksum file. In PowerShell, run `Get-FileHash .\Fusion-005-Windows.zip -Algorithm SHA256` from the download folder. Substitute the source filename if needed. GitHub's repository ZIP has a different hash.

## Windows installation

You need 64-bit Windows, an x86-64-v3 CPU, a Vulkan-capable GPU with its Windows driver, the Microsoft Visual C++ x64 Redistributable and **64-bit Python 3.11 or later** with Tcl/Tk. Add `python.exe` to PATH and keep assertions enabled. The Windows package requires no compiler, Vulkan SDK or additional Python packages.

For play, use your own compatible game installation, a controller and a 3840 × 2160 display. Back up your saves. Allow at least 12 GiB free for preparation, plus space for the game and backups. Fusion is unsigned. No game, firmware, keys, saves or developer cache are included.

1. Use **Extract All** on `Fusion-005-Windows.zip`. Choose a fresh, writable NTFS folder outside your game and any older installation. Your account needs permission to create file symbolic links.
2. Open the extracted `Fusion` folder. Keep all files together. In File Explorer's address bar, type `cmd` and press Enter.
3. Run `PlayFusion.cmd --check`. Look for **Installation check passed**. If the check fails, fix the reported error before continuing.
4. Run `PlayFusion.cmd` or double-click it. Choose **2 — First-Time Setup** and select the game's `eboot.bin`. Keep the windows open and leave the controls alone during preparation. Closing a discovery window can cancel setup.
5. After setup succeeds, choose **1 — Quick Launch** on later visits. Exit normally so Fusion can save what it learns locally.

The installation check tests the launcher files, checksum helper, fonts, Tk, Vulkan loader and executable startup in help mode. It does not test gameplay, rendering or controller input.

## Build from source

Install Visual Studio or Build Tools with the C++ desktop workload, MSVC x64 tools and Windows SDK. You also need LLVM (`clang-cl` and `lld-link`), Git, CMake, Ninja, Python with Tk and the Vulkan SDK with `glslangValidator` on PATH. See [BUILDING.md](BUILDING.md) for tool checks.

1. Extract `Fusion-005-Source.zip` to a short, writable path. Open the **x64 Native Tools Command Prompt** in the folder containing `Build.cmd` and `CMakeLists.txt`. For a repository checkout, use the repository root.
2. Run `Build.cmd`. The first build downloads pinned dependencies, compiles Fusion and stages the launcher. Wait for **Build complete**. If a download fails, check network access and retry in a fresh extraction.
3. Run `build\PlayFusion.cmd --check`, then `build\PlayFusion.cmd`. Choose **2 — First-Time Setup** as described above.

**Verification status.** Both the Windows package and the source build reached the launcher menu in fresh folders. The source build used verified local copies of the pinned upstream dependencies. The test machine could not resolve GitHub during a fresh download, so the online dependency step remains unverified. First-time game preparation and gameplay have not been verified to completion on this package.

## What to expect

Fusion reconstructs a 3840 x 2160 output from 1664 x 936 and uses 2x frame generation when possible. Generated frames contribute to output FPS. Input and game updates still depend on native frames.

| Take 005 development showcase | Result |
| --- | ---: |
| Native average | 20.25 FPS |
| Output average | 39.30 FPS |
| Native 1% low | 4.58 FPS |
| Recorded duration | 12 min 46 s |

The showcase used an i9-9900K, RTX 3080 Ti and a mature private cache with a separate recording executable. Initial discovery can stall for long periods. Revisiting scenes may reduce compilation pauses. New areas can still stutter or freeze. No minimum performance is promised.

## Development and attribution

See [build instructions](BUILDING.md), [upstream history and credits](UPSTREAM.md), [licence](LICENSE), [notices](NOTICE.md) and [third-party terms](LICENSES). Fusion is independent of Sony, Marvel and Insomniac Games.

When reporting an issue, include your GPU, driver version, CPU, setup stage and redacted error text. Keep game files, caches, dumps, save data and personal paths out of reports.
