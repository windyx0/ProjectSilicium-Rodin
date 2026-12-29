@echo off
set "PATH=D:\mesa\tools_win;D:\mesa\build_panvk_x64\src\panfrost\clc;D:\llvm-mingw\bin;D:\Downloads;%PATH%"
ninja -C D:\mesa\build_panvk_arm64 -k 25 src/panfrost/vulkan/vulkan_panfrost.dll
