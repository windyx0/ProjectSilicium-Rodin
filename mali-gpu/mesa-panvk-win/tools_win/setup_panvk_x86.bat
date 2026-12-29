@echo off
call "D:\Visual Studio\VC\Auxiliary\Build\vcvarsall.bat" x64_x86
if errorlevel 1 exit /b 1
set "PATH=D:\mesa\tools_win;C:\Program Files\LLVM\bin;D:\Downloads;%PATH%"
if exist "D:\mesa\build_panvk_x86" rmdir /s /q "D:\mesa\build_panvk_x86"
meson setup D:\mesa\build_panvk_x86 D:\mesa ^
  --cross-file D:\mesa\tools_win\msvc_x86_cross.txt ^
  -Dplatforms=windows ^
  -Dvulkan-drivers=panfrost ^
  -Dgallium-drivers= ^
  -Dglx=disabled -Degl=disabled -Dgles1=disabled -Dgles2=disabled -Dopengl=false ^
  -Dllvm=disabled -Dpanfrost-rust=false -Dmesa-clc=system ^
  -Dzstd=disabled -Dzlib=disabled -Dexpat=disabled -Dxmlconfig=disabled ^
  -Dbuildtype=release -Db_vscrt=mt
