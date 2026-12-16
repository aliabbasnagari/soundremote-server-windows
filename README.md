# SoundRemote server

Desktop app that pairs up with Android device via [SoundRemote client](https://github.com/SoundRemote/client-android) to:
* Capture and send audio to the client device.
* Emulate keyboard shortcuts received from the client. Certain shortcuts like `Ctrl + Alt + Delete` or `Win + L` aren't currently supported.

![Main window](https://github.com/user-attachments/assets/1b86c980-132d-4661-87ed-dbe3dd670a8a "Main window")

## Build

Prerequisites:
  - Visual Studio 2022
  - vcpkg integrated with MSBuild in Visual Studio

### Building with CMake (cross-platform port, in progress)

The project is being migrated from MSBuild to CMake (see `PHASES.md`). The Visual
Studio solution remains the canonical Windows build until Phase 2 lands.

Additional prerequisites:
  - CMake 3.20+
  - vcpkg, with the `VCPKG_ROOT` environment variable set to your vcpkg clone
  - Ninja (Linux/macOS)

```sh
cmake --preset linux-gcc       # or: windows-x64, linux-clang, macos
cmake --build --preset linux-gcc
ctest --preset windows-x64     # Windows: runs the test suite
```

On Linux/macOS the CMake build currently produces a stub `SoundRemote` binary;
the real backends land in Phases 2-5.
