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
  - Linux: `pkg-config` and the PulseAudio and XTest client libraries, e.g.
    `sudo apt install pkg-config libpulse-dev libxtst-dev libdbus-1-dev libei-dev libxkbcommon-dev libwxgtk3.2-dev`.
    `libei-dev` and `libxkbcommon-dev` are optional, they are for keyboard shortcuts on Wayland.
    `libwxgtk3.2-dev` is optional too, without it only the terminal version is built.

```sh
cmake --preset linux-gcc       # or: windows-x64, linux-clang, macos
cmake --build --preset linux-gcc
ctest --preset linux-gcc       # runs the test suite
```

The Linux keyboard tests are skipped unless `SOUNDREMOTE_TEST_DISPLAY` names an X server to
press keys on. Use a separate one, e.g.
`xvfb-run -a sh -c 'SOUNDREMOTE_TEST_DISPLAY=$DISPLAY ctest --preset linux-gcc'`.

On macOS the build currently produces the tests and a stub `SoundRemote` binary.

## Linux (preview)

There are two programs. They work the same way and share the settings, so use one at a time:

- `SoundRemote-gui` has a window like the one on Windows.
- `SoundRemote` runs in a terminal. It doesn't need a desktop or GUI libraries, so it also works on
  a headless computer.

`cmake --install <build directory>` installs both and adds SoundRemote to the applications menu.
Audio is captured from PipeWire (through `pipewire-pulse`) or PulseAudio.

Terminal version:

```sh
./SoundRemote                  # stream the default playback device, Ctrl+C to stop
./SoundRemote --list-devices   # show the devices that can be captured
./SoundRemote --device ID      # capture another device and remember the choice
```

It prints the addresses to enter in the Android app. If the app can't connect, check that the
firewall allows incoming UDP packets on the port shown at the start (15711 by default).
Settings are stored in `~/.config/soundremote/settings.ini`.

Keyboard shortcuts received from the client:

- **X11 (Xorg) sessions:** all keys work.
- **Wayland sessions** (the default in most current distributions): media and volume keys always
  work. They control the running media player and the default playback device directly. For other
  shortcuts the desktop asks for permission to control the keyboard when the first one arrives, so
  allow it on the computer. If you let the desktop remember the choice, it won't ask again. This
  needs GNOME 45 or newer, or a recent KDE Plasma 6. Other desktops, like Sway, only get media and
  volume keys.

The app says at the start if some of the keys don't work.
