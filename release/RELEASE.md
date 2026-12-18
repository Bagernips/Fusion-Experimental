# Fusion Experimental 005 - 18 December 2026

This Windows x64 preview includes local graphics and compute preparation, a performance overlay, 4K reconstruction and 2x frame generation. The portable launcher starts with recording inactive. The application writes its learned data locally.

## Install one package

- **Windows** includes the executable. Extract Fusion-005-Windows.zip and run `Fusion\PlayFusion.cmd --check`, then `Fusion\PlayFusion.cmd`.
- **Source** requires a compiler and an internet connection. Follow [BUILDING.md](../BUILDING.md), run `Fusion\Build.cmd` from the x64 developer prompt, then use `Fusion\build\PlayFusion.cmd`.
- **Repository ZIP** contains both archives in `release`. Extract one of them separately. The repository root does not contain a ready-to-run launcher.

## Validation limits

The isolated RC 005 test started without a Fusion cache or saves. It indexed 1,645 programs. The test was manually closed after 6 minutes 32 seconds, before the required combat sample. Fusion rejected the incomplete calibration. No total setup time or prepared gameplay benchmark is available.

During the partial discovery run, 2,076 native and 1,742 generated presentations were observed over 357.752 seconds. The interval averaged 5.80 native and 10.67 combined FPS, excluding repeats. The longest native interval was 74.16 seconds. This measurement includes discovery stalls and does not represent prepared gameplay.

The Take 005 development recording averaged 20.25 native and 39.30 combined FPS over 12 minutes 46 seconds with mature learning. Its original executable had a different hash. The preview rebuilds the presentation unit using a relative source path. The original recording, its session settings and its cache are excluded.

The executable is unchanged from RC 005. Packaging omits two optional cursor images and the trophy sound. The corresponding optional copy steps were removed from the source build. Missing-resource messages may appear and these effects may be unavailable. Independent builds from fresh source extractions produced the launcher using verified copies of the pinned upstream dependencies. The online fetch step remains unverified because the test environment could not resolve GitHub. The Windows and source-built launchers passed the installation check and reached the menu. End-to-end first-time preparation and gameplay remain unverified.

## Integrity

The Windows executable SHA-256 is `6c8225401f00c1dee07fdcd5218d46cdc0b28bd0381205544c0d58a96e59e3f1`. The package is unsigned. For offline verification, download both ZIPs, [SHA256SUMS.txt](SHA256SUMS.txt) and [verify.py](verify.py) into the same directory. Run `python -B verify.py` with Python 3.11 or later. To check just one ZIP, place it with the checksum file and verifier, then run `python -B verify.py --only Windows` or `python -B verify.py --only Source`. Each ZIP also contains its own file manifest.

The source distribution includes build instructions and dependency pins. Additional upstream downloads are required. Retain the accompanying licences and notices.
