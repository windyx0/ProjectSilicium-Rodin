@echo off
call "D:\Visual Studio\VC\Auxiliary\Build\vcvarsall.bat" x64_x86
if errorlevel 1 exit /b 1
set "PATH=D:\mesa\tools_win;C:\Program Files\LLVM\bin;D:\Downloads;%PATH%"
if exist "D:\mesa\build_zink_x86" rmdir /s /q "D:\mesa\build_zink_x86"
meson setup D:\mesa\build_zink_x86 D:\mesa ^
  --cross-file D:\mesa\tools_win\msvc_x86_cross.txt ^
  -Dplatforms=windows ^
  -Dgallium-drivers=zink ^
  -Dvulkan-drivers= ^
  -Dopengl=true ^
  -Dgles1=disabled -Dgles2=disabled -Degl=disabled -Dglx=disabled ^
  -Dllvm=disabled -Dzstd=disabled -Dzlib=disabled -Dexpat=disabled -Dxmlconfig=disabled ^
  -Dbuildtype=release -Db_vscrt=mt
