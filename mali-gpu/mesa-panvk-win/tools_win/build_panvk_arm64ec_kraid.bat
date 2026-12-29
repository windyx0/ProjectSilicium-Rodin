@echo off
call "D:\Visual Studio\VC\Auxiliary\Build\vcvarsall.bat" x64
if errorlevel 1 exit /b 1
set "PATH=D:\mesa\tools_win;D:\mesa\build_panvk_x64\src\panfrost\clc;D:\llvm-mingw\bin;D:\Downloads;%USERPROFILE%\.cargo\bin;%PATH%"
set "LIBCLANG_PATH=C:\Program Files\LLVM\bin"
ninja -C D:\mesa\build_panvk_arm64ec_kraid src/panfrost/vulkan/vulkan_panfrost.dll
