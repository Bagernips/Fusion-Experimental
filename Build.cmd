@echo off
setlocal
pushd "%~dp0" || exit /b 1
python tools\dependencies.py || goto failed
python tools\ffmpeg_pin.py || goto failed
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DKYTY_BUILD_LAUNCHER=OFF -DKYTY_PGO_GENERATE=OFF || goto failed
cmake --build build --target kyty_emulator --parallel 4 || goto failed
python tools\stage_local.py || goto failed
call build\PlayFusion.cmd --check || goto failed
popd
exit /b 0
:failed
popd
exit /b 1
