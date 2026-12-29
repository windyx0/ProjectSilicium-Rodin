@echo off
set "PATH=D:\mesa\tools_win;D:\mesa\build_panvk_x64\src\panfrost\clc;D:\llvm-mingw\bin;D:\Downloads;%PATH%"
if exist "D:\mesa\build_panvk_arm64" rmdir /s /q "D:\mesa\build_panvk_arm64"
meson setup D:\mesa\build_panvk_arm64 D:\mesa ^
  --cross-file D:\mesa\tools_win\mingw_arm64_cross.txt ^
  -Dplatforms=windows ^
  -Dvulkan-drivers=panfrost ^
  -Dgallium-drivers= ^
  -Dglx=disabled -Degl=disabled -Dgles1=disabled -Dgles2=disabled -Dopengl=false ^
  -Dllvm=disabled -Dpanfrost-rust=false -Dmesa-clc=system -Dprecomp-compiler=system ^
  -Dzstd=disabled -Dzlib=disabled -Dexpat=disabled -Dxmlconfig=disabled ^
  -Dbuildtype=release
