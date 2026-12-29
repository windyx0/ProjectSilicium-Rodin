# Mali-G720 (MT6899) на Windows 11 ARM64: архитектура и сборка

## Архитектура стека

```text
Приложение (Vulkan / DirectX 11/12 / OpenGL)
   ├── DirectX 11/12 ──► panDXVK / VKD3D-Proton
   ├── OpenGL ─────────► Mesa Zink / WGL
   └── Vulkan ─────────► Vulkan-Loader (ARM64 / ARM64EC / x64 / x86)
                              │
                              ▼
                  Mesa PanVK Windows ICD
                 (mali-gpu/mesa-panvk-win)
                              │
              src/panfrost/win_compat/win_panthor_drm.c
            (эмуляция DRM/Panthor ioctl поверх DeviceIoControl)
                              │
                              ▼
                   mt6899gpu.sys (KMD, ARM64)
                 (drivers/mt6899gpu/mt6899gpu.c)
                              │
                              ▼
      Mali-G720 MMIO @ 0x13000000 (1 MB + Doorbells 0..7)
            Valhall Arch 12.8 r0p1 / CSF v3.0
```

## Основные компоненты

### 1. Ядерный драйвер `mt6899gpu`
- Файлы: `drivers/mt6899gpu/{mt6899gpu.c,mt6899gpu.h,mt6899gpu.inf,gputest22.c,deploy_test22.py}`.
- Экспортируемые `IOCTL_MT6899GPU_*`:
  - управление питанием/частотой (`SET_OPP`),
  - аллокация/уничтожение BO (`BO_CREATE`, `BO_DESTROY`, `BO_MAP_CPU`, `BO_UNMAP_CPU`),
  - виртуальная память GPU (`VM_CREATE`, `VM_DESTROY`, `VM_BIND`),
  - группы CSF (`GROUP_CREATE` и др.).
- Внешний firmware-файл `mali_csffw.bin` (307 200 байт) не включён в репозиторий; извлекается с собственного устройства (`/vendor/firmware/`).

### 2. Mesa PanVK Windows (`mali-gpu/mesa-panvk-win/`)
- Upstream base: Mesa commit `3782594` (`v3d: enable sample rate shading on V3D 7.1.10`).
- Применение патча:
  ```bash
  git clone https://gitlab.freedesktop.org/mesa/mesa.git
  cd mesa
  git checkout 3782594
  git apply /path/to/mali-gpu/mesa-panvk-win/mesa-panvk-mt6899-win.patch
  cp -r /path/to/mali-gpu/mesa-panvk-win/win_compat src/panfrost/win_compat
  cp -r /path/to/mali-gpu/mesa-panvk-win/tools_win tools_win
  ```
- В `tools_win/` включены cross-файлы и сборочные `.bat` для всех целей:
  - `setup_panvk_arm64.bat` / `build_panvk_arm64.bat`
  - `setup_panvk_arm64ec.bat` / `setup_panvk_arm64ec_kraid.bat` / `build_panvk_arm64ec_kraid.bat`
  - `setup_panvk_x64.bat` / `build_panvk_x64.bat`
  - `setup_panvk_x86.bat` / `build_panvk_x86.bat`
  - `setup_zink_x64.bat` / `build_zink_x64.bat`
  - `setup_zink_x86.bat` / `build_zink_x86.bat`
- Для `mesa_clc` / `vtn_bindgen2` на Windows используются мосты `wsl_bridge.py` / `wsl_sys_bridge.py` (сами Linux-бинарники `wsl_bin/` исключены из Git).

### 3. `panDXVK` (`mali-gpu/pandxvk/`)
- Upstream base: `https://github.com/isygold/panDXVK.git` commit `a70b8fb`.
- Применение патча:
  ```bash
  git clone https://github.com/isygold/panDXVK.git
  cd panDXVK
  git checkout a70b8fb
  git apply /path/to/mali-gpu/pandxvk/pandxvk-mt6899-win.patch
  cp /path/to/mali-gpu/pandxvk/build-arm64ec.txt .
  cp -r /path/to/mali-gpu/pandxvk/tools/* tools/
  ```
- В `tools/` лежат `Apply-DXVK.ps1`, тюнингованный `dxvk.conf`, диагностические тесты `d3d11_test_x64.cpp` и `d3d11_ue4_diag_x64.cpp`, а также `glslang_bridge.py`.

### 4. Vulkan-Loader ARM64/ARM64EC (`mali-gpu/vulkan-loader-arm64/`)
- Upstream commits: `Vulkan-Headers` `ca4ece4` (Vulkan-Docs 1.4.370), `Vulkan-Loader` `664d675`.
- Используйте CMake с `mingw_arm64_toolchain.cmake` / `mingw_arm64ec_toolchain.cmake` (см. [../mali-gpu/vulkan-loader-arm64/README.md](../mali-gpu/vulkan-loader-arm64/README.md)).

### 5. Бенчмарки и GameHub-релизы
- `mali-gpu/benchmarks/vk_bench.c` — кроссплатформенный Vulkan-бенчмарк.
- `mali-gpu/benchmarks/glcheck.c` — проверка OpenGL/WGL контекста.
- `mali-gpu/benchmarks/GameHub-SHA256SUMS.txt` — контрольные суммы релизных сборок PanVK/DXVK/VKD3D (архивы рекомендуется публиковать в GitHub Releases).
