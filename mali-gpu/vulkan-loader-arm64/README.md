# Vulkan-Loader & Vulkan-Headers (ARM64 / ARM64EC)

Инструментальные файлы CMake для кросс-сборки через `llvm-mingw`:
- `mingw_arm64_toolchain.cmake` — цель `aarch64-w64-mingw32`.
- `mingw_arm64ec_toolchain.cmake` — цель `arm64ec-w64-mingw32`.

Проверенные upstream-коммиты:
- `KhronosGroup/Vulkan-Headers`: `ca4ece4` (`Update for Vulkan-Docs 1.4.370`)
- `KhronosGroup/Vulkan-Loader`: `664d675` (`build: Update to header 1.4.370`)

## Пример сборки (ARM64)
```bash
cmake -S Vulkan-Headers -B build_headers -G Ninja \
  -DCMAKE_INSTALL_PREFIX="$PWD/stage"
cmake --install build_headers

cmake -S Vulkan-Loader -B build_loader -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/mingw_arm64_toolchain.cmake" \
  -DCMAKE_PREFIX_PATH="$PWD/stage" \
  -DBUILD_TESTS=OFF
cmake --build build_loader
```
