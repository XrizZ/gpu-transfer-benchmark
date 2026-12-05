# GPU Transfer Benchmark

A Windows desktop application for comparing texture-upload and GPU-transfer paths through OpenGL, CUDA/OpenGL interoperability, and Vulkan. It displays the generated or loaded textures and reports throughput and latency measurements, with optional comparison export to CSV.

## Requirements

- Windows 10 or later, x64
- Visual Studio 2026 with the C++ desktop workload and Windows SDK
- CUDA Toolkit and a compatible NVIDIA driver (CUDA support)
- vcpkg for the Vulkan headers listed in `vcpkg.json`

GLEW and Dear ImGui are included under `GPUBenchmark\glew` and `GPUBenchmark\third_party\imgui`. Their upstream license notices should be retained with the project.

## Build

1. Clone the repository and open `GPUBenchmark.sln` in Visual Studio.
2. Install the manifest dependencies from the repository root with vcpkg:

   ```powershell
   vcpkg install --triplet x64-windows
   ```

3. Install/configure the CUDA Toolkit so `CUDA_PATH` points to its installation directory. The project uses CUDA headers and libraries from this location and copies the CUDA runtime DLL beside the built application.
4. Select the `x64` platform and build the `Debug` or `Release` configuration.

The Visual Studio project targets C++23. The vcpkg-installed directory and all build outputs are local/generated files and are intentionally excluded from Git.

## Use

Run `GPUBenchmark.exe`, choose OpenGL, CUDA, or Vulkan, configure the source and buffer count, and start a benchmark. The default source image is `GPUBenchmark\testImage.jpg`; PNG, JPEG, and TGA images can also be selected in the UI. Benchmark results can be exported to CSV from the application.

The APIs measure different portions of the transfer path, so their results are useful for comparing behavior on the same machine but are not perfectly equivalent measurements. Vulkan reports GPU-timed buffer-to-image copies and does not display its destination images in the OpenGL-rendered window.

## Screenshots

### OpenGL upload benchmark

![OpenGL benchmark window](Screenshot_GL.png)

### CUDA upload benchmark

![CUDA benchmark window](screenshot_CUDA.png)

### Sequential benchmark report

![Benchmark comparison report](screenshot_Report.png)

## License

This project is distributed under the GNU General Public License, version 3 (GPL-3.0); see [`LICENSE`](LICENSE). Third-party components retain their own licenses and notices, including Dear ImGui's `GPUBenchmark\third_party\imgui\LICENSE.txt` and the notices in the bundled GLEW headers.