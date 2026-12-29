@echo off
call "D:\Visual Studio\VC\Auxiliary\Build\vcvarsall.bat" x64
if errorlevel 1 exit /b 1
set "PATH=D:\mesa\tools_win;C:\Program Files\LLVM\bin;D:\Downloads;%PATH%"
set "CC=clang-cl"
set "CXX=clang-cl"
set "CC_LD=lld-link"
set "CXX_LD=lld-link"
ninja -C D:\mesa\build_panvk_x64 -k 25
