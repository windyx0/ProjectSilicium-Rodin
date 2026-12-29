@echo off
call "D:\Visual Studio\VC\Auxiliary\Build\vcvarsall.bat" x64
if errorlevel 1 exit /b 1
set "PATH=D:\mesa\tools_win;C:\Program Files\LLVM\bin;D:\Downloads;%PATH%"
set "CC=clang-cl"
set "CXX=clang-cl"
set "CC_LD=lld-link"
set "CXX_LD=lld-link"
if exist "D:\mesa\build_panvk_x64" rmdir /s /q "D:\mesa\build_panvk_x64"
meson setup D:\mesa\build_panvk_x64 D:\mesa ^
  -Dplatforms=windows ^
  -Dvulkan-drivers=panfrost ^
  -Dgallium-drivers= ^
  -Dglx=disabled -Degl=disabled -Dgles1=disabled -Dgles2=disabled -Dopengl=false ^
  -Dllvm=disabled -Dpanfrost-rust=false -Dmesa-clc=system ^
  -Dzstd=disabled -Dzlib=disabled -Dexpat=disabled -Dxmlconfig=disabled ^
  -Dbuildtype=release -Db_vscrt=mt
