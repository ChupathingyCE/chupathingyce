# Xbox One (2013 Jaguar APU) UWP Direct3D 11 Target

This directory holds the UWP Game Mode packaging and Direct3D 11 (`D3D_FEATURE_LEVEL_10_1`) configuration for original Xbox One consoles (`ninja uwp64`).

## Key Constraints
- **Target Architecture:** `x64` (`Windows.Universal` / `Windows.Xbox` Dev Mode)
- **Graphics Backend:** `bgfx` Direct3D 11 (`display.renderer = "d3d11"`, `BGFX_CONFIG_VIDEO=0`), avoiding runtime OpenGL-to-D3D12 translation overhead on the 1.75 GHz Jaguar CPU.
- **Feature Level:** `D3D_FEATURE_LEVEL_10_1` (`tools/bgfx-patches/0012-winrt-d3d11-fl10-1.patch`) with `vs_4_1` / `ps_4_1` shaders compiled via bundled `d3dcompiler_47.dll`.
- **Game Mode:** Enabled via `expandedResources` in `Package.appxmanifest` and verified in Xbox Dev Home (**View details -> App type -> Game**).

- **Build Status:** POSIX `getcwd`/`chdir`/`mkdir`/`rmdir` mapped to UCRT `_getcwd`/`_chdir`/`_mkdir`/`_rmdir` for UWP compilation.
- **CPU Target:** `-march=btver2` (2013 AMD Jaguar APU), frame-paced `GetWriteWatch`, and dirty-tracked uniforms (`v0.9.2.13`).
