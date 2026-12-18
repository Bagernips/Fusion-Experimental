# Fusion for Windows x64 · Experimental 005

Use Windows x64 with x86-64-v3 support, Vulkan, the Visual C++ x64 runtime, Python 3.11+ with Tk on PATH and a controller. Use standard Python settings with assertions enabled. The temporary game view requires permission to create file symbolic links on a filesystem that supports them. The app needs more than 7 GiB free plus space for temporary data and backups.

Extract into a new writable folder outside the game and separate from other Fusion installations. Keep all files together. This preview targets your own compatible installation of PPSA03671 version 01.001.005 and checks both executable and configuration. It uses Fusion 4K reconstruction from 1664 × 936 and Fusion 2× frame generation. Use a 3840 × 2160 display.

## Choose an option in PlayFusion.cmd

1. **Quick Launch** verifies the cache against the installation, driver and game. An empty installation starts automatic setup. Exit the game normally so Fusion can persist additional work.
2. **First-Time Setup** asks for your local eboot.bin. Fusion indexes local programs, generates its own controller sequence and runs disposable sessions. Keep the windows visible and leave the controls alone until the game launches for play. Setup needs a vacant slot in the temporary profile. It may retry the opening once. The console shows progress through discovery, alternate camera views, worker jobs and an additional menu pass. Allow tens of minutes. A verified combined cache can skip work.
3. **Rebuild Cache** sets the previous cache aside. It can reuse a compatible, verified journal or rediscover locally when needed. Keep backup folders until you have confirmed success. If verification fails, preserve your saves and avoid mixing files from different installs.

The preparation run and normal play select Farm in a temporary view. The supplemental menu pass selects Cabin. These views copy the relevant configuration locally and link to installed content. Closing a discovery window early can cancel preparation. A failed or interrupted run may leave temporary files. Never share the working folder.

## Command line

Run these commands separately from the extracted Fusion folder.

```bat
PlayFusion.cmd --check
PlayFusion.cmd --mode setup --prepare-only
PlayFusion.cmd --verify
PlayFusion.cmd --mode quick
```

The first command checks the launcher profile without entering the game. Use the archive verifier for the full file list. The second runs preparation without starting the final controller session.

## What stays local

Fusion keeps the game path, settings, saves, driver cache, journal, generated stages and usage logs on this PC. Each new scene can demand unfamiliar shader combinations. Revisiting learned content may reduce compilation pauses. Some freezes and slow frames remain possible. After a successful combined session the launcher can save first-controller-coverage.json and last-coverage.json with counts of requested and previously prepared keys. A key match alone cannot establish driver execution time.


## RC 005

This is an unsigned experimental build. First-time setup has not been verified to completion. It uses the Take 005 recorder source rebuilt with a relative source path. Recording is inactive. Setup creates new local data. The published Take 005 figures measured a separate, mature installation. Allow at least 12 GiB of free space for testing, more for backups.
