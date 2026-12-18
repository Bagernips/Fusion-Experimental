# Fusion Experimental 005 | Build from source

Use Windows x64 with Visual Studio or Build Tools (Desktop development with C++, MSVC x64 tools and Windows SDK). Install LLVM with clang-cl and lld-link, Git for Windows, recent CMake and Ninja, 64-bit Python 3.11+ with Tcl/Tk, and the Vulkan SDK with glslangValidator. Make these tools available on PATH. Use the x64 Native Tools Command Prompt. Internet access to GitHub, its release downloads and raw.githubusercontent.com is required for a normal fresh build. Reserve additional disk space for dependencies and compilation.

In the x64 developer prompt run these checks. Each tool needs to resolve to a real installation.

```bat
where cl rc clang-cl lld-link git cmake ninja python glslangValidator
python -c "import sys, tkinter; print(sys.version, sys.maxsize, tkinter.TkVersion)"
```

1. Extract the **source ZIP** to a short, fresh, writable NTFS path, for example `C:\Dev\Fusion`. Open the x64 Native Tools Command Prompt in the directory containing `Build.cmd` and `CMakeLists.txt`.
2. Run `Build.cmd`. Wait for exit code 0 and the installation check to pass. If the build fails, resolve the first error before trying to launch. After an interrupted dependency fetch, extract a fresh copy.
3. Confirm `build\Fusion.exe` and `build\PlayFusion.cmd` exist. Run `build\PlayFusion.cmd --check`, then `build\PlayFusion.cmd`. Keep the build folder together. The files under `distribution` are templates and cannot launch the emulator by themselves.

## What Build.cmd does

The script checks tools, fetches and checks 14 Git revisions listed in dependencies.json, and verifies the Windows FFmpeg ZIP by SHA-256. CMake obtains Opus, OpenXR, Xbyak, Zydis with Zycore, Zstd and ZArchive, applies the ZArchive patch, and verifies the Noto Sans downloads. Ninja compiles the Release target. The staging script links FusionStageChecksum.dll from the new xxHash library, copies the launcher and sets local integrity hashes. Four jobs are used unless CMAKE_BUILD_PARALLEL_LEVEL is set.

The check starts the executable in help mode, validates the profile and packaged runtime files, tests the checksum helper and checks Tk and the Vulkan loader. It does not start a game, exercise rendering, test controller input or certify hardware compatibility.

Use a fresh build directory, separate from any playable installation. Preserve your work if setup stops. For a missing tool, reopen the x64 developer prompt after fixing PATH. For a failed download, check network access and retry in a fresh extraction. Do not bypass failed hash checks. For a runtime error, check the Visual C++ x64 Redistributable, Vulkan driver and Python with Tk. See [setup](distribution/START.md) for play requirements.

Optional checks after fetching are `python tools\dependencies.py --check` and `python tools\test.py`. The latter runs six standalone compiler checks.

## Snapshot provenance

The base is ec6c3f18460d6b101bce61b51ca04dfef22ddaba. This snapshot takes the portable emulator source from preview 1950660121057e28577a9e87c80b5eee0e148ccd with Take 005's fusion/Recorder.h. The presenter includes this header. The RC executable was relinked from 234 preserved inputs and one new swapchain object compiled using a relative input filename. The PE timestamp was set to zero. The source archive includes updated portable scripts, omits the optional Qt targets and excludes the older test fixtures. No byte-identical reproduction from a network bootstrap is claimed.

The display kernel in fusion/LiveDisplay.h can be checked against fusion/UltraPlus.comp by running glslangValidator --target-env vulkan1.2 -V fusion/UltraPlus.comp -o host.spv and spirv-val --target-env vulkan1.2 host.spv. The checked 31584-byte kernel has SHA-256 fb42cca5dd220acd29a7b34f3a20645815738e1a8da0e547f2731f4310184926. It implements host-side reconstruction. Keep notices with copies.

FFmpeg Windows x64 release 9ac4cfd195f1 uses the source URL in LICENSES/ffmpeg/SOURCE.txt. The publisher lists SHA-256 d7c4eef6a028295fc7154c9f9efbbef45cc2b7f0dcbc6d688bf90f4bfab41552 for that source archive. The source tarball is a separate dependency.
