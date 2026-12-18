# Windows x64 source build

Use a fresh short writable directory, a Visual Studio x64 developer terminal with the Windows SDK, clang-cl, lld-link, Git, CMake, Ninja, Python 3.11+ with Tk, and Vulkan SDK tools including glslangValidator. Run Build.cmd from this directory. Internet access is needed for the dependencies. The build downloads the 14 Git projects in dependencies.json. CMake also uses pinned FetchContent sources and downloads Noto Sans fonts with SHA-256 checks. The Windows FFmpeg ZIP is checked before CMake configuration. The executable and helper are staged in build alongside the portable launcher. Use a clean build directory. Never build on top of your playable installation.

Run python tools/dependencies.py --check to check pins after fetching. Run python tools/test.py for six standalone compiler checks. Run build\\PlayFusion.cmd --check to check startup without gameplay.

## Snapshot provenance

The base is ec6c3f18460d6b101bce61b51ca04dfef22ddaba. This snapshot takes the portable emulator source from preview 1950660121057e28577a9e87c80b5eee0e148ccd with Take 005's fusion/Recorder.h. The presenter includes this header. The RC executable was relinked from 234 preserved inputs and one new swapchain object compiled using a relative input filename. The PE timestamp was set to zero. The source archive includes updated portable scripts, omits the optional Qt targets and excludes the older test fixtures. No byte-identical reproduction from a network bootstrap is claimed.

The display kernel in fusion/LiveDisplay.h can be checked against fusion/UltraPlus.comp by running glslangValidator --target-env vulkan1.2 -V fusion/UltraPlus.comp -o host.spv and spirv-val --target-env vulkan1.2 host.spv. The checked 31584-byte kernel has SHA-256 fb42cca5dd220acd29a7b34f3a20645815738e1a8da0e547f2731f4310184926. It implements host-side reconstruction. Keep notices with copies.

FFmpeg Windows x64 release 9ac4cfd195f1 uses the source URL in LICENSES/ffmpeg/SOURCE.txt. The publisher lists SHA-256 d7c4eef6a028295fc7154c9f9efbbef45cc2b7f0dcbc6d688bf90f4bfab41552 for that source archive. The source tarball is a separate dependency.
