@echo off
setlocal
pushd "%~dp0" || exit /b 1
python -B -c "import sys, tkinter;sys.exit(sys.version_info < (3,11) or sys.maxsize <= 2**32 or not __debug__)" || goto python_error
for %%P in (git cmake ninja clang-cl lld-link glslangValidator cl rc) do (
    where %%P.exe >nul 2>nul || (echo Missing %%P.exe. See BUILDING.md and use an x64 Native Tools Command Prompt. & goto failed)
)
python tools\dependencies.py || goto failed
python tools\ffmpeg_pin.py || goto failed
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DKYTY_BUILD_LAUNCHER=OFF -DKYTY_PGO_GENERATE=OFF || goto failed
if not defined CMAKE_BUILD_PARALLEL_LEVEL set "CMAKE_BUILD_PARALLEL_LEVEL=4"
cmake --build build --target kyty_emulator || goto failed
python tools\stage_local.py || goto failed
call build\PlayFusion.cmd --check || goto failed
echo Build complete. Start build\PlayFusion.cmd
popd
exit /b 0
:python_error
echo Use 64-bit Python 3.11+ with Tk and assertions enabled.
:failed
popd
exit /b 1
