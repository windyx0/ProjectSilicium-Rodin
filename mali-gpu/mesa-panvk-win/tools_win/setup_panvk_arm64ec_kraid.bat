@echo off
call "D:\Visual Studio\VC\Auxiliary\Build\vcvarsall.bat" x64
if errorlevel 1 exit /b 1
set "PATH=D:\mesa\tools_win;D:\mesa\build_panvk_x64\src\panfrost\clc;D:\llvm-mingw\bin;D:\Downloads;%USERPROFILE%\.cargo\bin;%PATH%"
set "LIBCLANG_PATH=C:\Program Files\LLVM\bin"
if exist "D:\mesa\build_panvk_arm64ec_kraid" rmdir /s /q "D:\mesa\build_panvk_arm64ec_kraid"
meson setup D:\mesa\build_panvk_arm64ec_kraid D:\mesa ^
  --cross-file D:\mesa\tools_win\mingw_arm64ec_kraid_cross.txt ^
  -Dplatforms=windows ^
  -Dvulkan-drivers=panfrost ^
  -Dgallium-drivers= ^
  -Dglx=disabled -Degl=disabled -Dgles1=disabled -Dgles2=disabled -Dopengl=false ^
  -Dllvm=disabled -Dpanfrost-rust=true -Dmesa-clc=system -Dprecomp-compiler=system ^
  -Dzstd=disabled -Dzlib=disabled -Dexpat=disabled -Dxmlconfig=disabled ^
  -Dbuildtype=release
