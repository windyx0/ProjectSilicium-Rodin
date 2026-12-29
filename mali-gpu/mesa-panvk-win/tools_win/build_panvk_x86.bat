@echo off
call "D:\Visual Studio\VC\Auxiliary\Build\vcvarsall.bat" x64_x86
if errorlevel 1 exit /b 1
set "PATH=D:\mesa\tools_win;C:\Program Files\LLVM\bin;D:\Downloads;%PATH%"
ninja -C D:\mesa\build_panvk_x86 -k 25 src/panfrost/vulkan/vulkan_panfrost.dll
