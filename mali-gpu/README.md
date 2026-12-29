# Mali-G720 Windows / PanVK / panDXVK / Vulkan-Loader

Полный пользовательский графический стек для **Mali-G720 (Valhall Arch 12.8 r0p1 / CSF v3.0)** поверх ядерного драйвера `mt6899gpu.sys`:

- `mesa-panvk-win/` — модификации Mesa (base commit `3782594`):
  - `mesa-panvk-mt6899-win.patch` — полный `git diff` (55 файлов).
  - `win_compat/` — слой совместимости Linux DRM/Panthor ↔ Windows `IOCTL_MT6899GPU_*` (`win_panthor_drm.c`, POSIX-заголовки `ioctl.h`, `mman.h`, `poll.h`, `xf86drm.h` и др.).
  - `overlay/` — читаемые копии всех изменённых файлов Mesa.
  - `tools_win/` — cross-files, сборочные `.bat` для ARM64 / ARM64EC / Kraid / x64 / x86 и микротесты (`vktest_*.c`, `gltest_*.c`, `glbench_x64.c`, SPIR-V заголовки).
- `pandxvk/` — форк/патчи для `isygold/panDXVK` (base commit `a70b8fb`):
  - `pandxvk-mt6899-win.patch`, `overlay/`, `build-arm64ec.txt`, `tools/` (`Apply-DXVK.ps1`, `dxvk.conf`, `d3d11_*_x64.cpp`, `glslang_bridge.py`).
- `vulkan-loader-arm64/` — CMake MinGW toolchains для сборки `Vulkan-Loader` (`664d675`) и `Vulkan-Headers` (`ca4ece4`) под ARM64 / ARM64EC.
- `benchmarks/` — `vk_bench.c`, `glcheck.c` и `GameHub-SHA256SUMS.txt` (хеши готовых сборок PanVK/DXVK/VKD3D для GitHub Releases).

Подробная архитектура и порядок сборки — в [../docs/MALI_G720_WINDOWS_PORT.md](../docs/MALI_G720_WINDOWS_PORT.md).
