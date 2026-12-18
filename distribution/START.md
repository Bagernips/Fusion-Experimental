# Fusion Experimental 005 | Setup and recovery

Use 64-bit Windows, an x86-64-v3 CPU, a Vulkan GPU with its Windows driver, the Microsoft Visual C++ x64 Redistributable and 64-bit Python 3.11+ including Tcl/Tk. Put python.exe on PATH and leave Python assertions enabled. No pip packages are needed.

For play, use your own compatible installation of Marvel's Wolverine (PPSA03671, 01.001.005), a controller and a 3840 x 2160 display. Back up your saves. Keep Fusion in a separate writable NTFS folder with permission to create file symbolic links. Allow at least 12 GiB free for local preparation, plus game and backup space. The Windows build is unsigned. No game, firmware, keys, saves or learned cache are included.

Run the commands below from the folder containing both Fusion.exe and PlayFusion.cmd. This is Fusion in the Windows ZIP or Fusion\build after compiling the source.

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

The check starts the executable in help mode, validates the profile and packaged runtime files, tests the checksum helper and checks Tk and the Vulkan loader. It does not start a game, exercise rendering, test controller input or certify hardware compatibility. The second command prepares without starting the final controller session. Use --verify only after preparation.

## What stays local

Fusion keeps the game path, settings, saves, driver cache, journal, generated stages and usage logs on this PC. Each new scene can demand unfamiliar shader combinations. Revisiting learned content may reduce compilation pauses. Some freezes and slow frames remain possible. After a successful combined session the launcher can save first-controller-coverage.json and last-coverage.json with counts of requested and previously prepared keys. A key match alone cannot establish driver execution time.


## Experimental 005

This is an unsigned experimental build. First-time setup has not been verified to completion. It uses the Take 005 recorder source rebuilt with a relative source path. Recording is inactive. Setup creates new local data. The published Take 005 figures measured a separate, mature installation. Allow at least 12 GiB of free space for testing, more for backups.
