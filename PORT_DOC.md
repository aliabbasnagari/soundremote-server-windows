# Cross-Platform Feasibility Report: SoundRemote Server

## Project Summary

**SoundRemote Server** is a Windows desktop application (C++20) that:
- Captures system audio (playback loopback or microphone) via WASAPI
- Resamples audio if needed via Windows Media Foundation
- Encodes audio to Opus format
- Streams audio to paired Android clients over UDP
- Emulates keyboard shortcuts received from clients via `SendInput`
- Provides a native Win32 GUI (window, combo box, buttons, progress bar, menus)
- Checks GitHub releases for updates via WinHTTP

**Build system**: Visual Studio 2022, MSBuild (.vcxproj), vcpkg (manifest mode)
**Dependencies**: Boost.Asio, Boost.JSON, SimpleIni, Opus
**Target**: Windows 7+ (x86/x64), MSVC v143 toolset

---

## Verdict: YES — Cross-Platform is Achievable

The project **can** be made cross-platform for Linux, Windows, and macOS. All core functionality has established equivalents on every target OS. However, the effort is **substantial** because the current codebase is deeply coupled to Windows-specific APIs across multiple layers. Below is the detailed breakdown.

---

## Layer-by-Layer Analysis

### 1. Network Layer — ✅ Already Cross-Platform

| Component | Current | Portability |
|-----------|---------|-------------|
| `Server.cpp/h` | Boost.Asio UDP sockets, coroutines | **Portable as-is** |
| `Clients.cpp/h` | std::shared_mutex, std::chrono, Boost.Asio types | **Portable as-is** |
| `NetDefines.h` | Plain structs, Boost.Asio IP address | **Portable as-is** |
| `NetUtil.cpp` — packet serialization | Custom binary protocol, no OS deps | **Portable as-is** |
| `NetUtil.cpp` — `getLocalAddresses()` | `iphlpapi.h` (`GetIpAddrTable`) | **Needs replacement** |

**Action needed**: Replace `getLocalAddresses()` with a portable implementation:
- Linux/macOS: `getifaddrs()` (POSIX)
- Or use Boost.Asio's `boost::asio::ip::address` with platform-specific interface enumeration

**Effort**: Low (single function, ~30 lines)

---

### 2. Audio Capture — ⚠️ Major Rewrite Required

| Component | Current (Windows) | Linux Equivalent | macOS Equivalent |
|-----------|-------------------|------------------|------------------|
| `AudioCapture.cpp/h` | WASAPI (`IAudioClient`, `IAudioCaptureClient`) | PulseAudio / PipeWire / ALSA | CoreAudio (AudioUnit/AudioQueue) |
| Device enumeration | `IMMDeviceEnumerator` | PulseAudio `pa_context_get_sink_input_list` / PipeWire registry | `AudioObjectGetPropertyData` |
| Loopback capture | `AUDCLNT_STREAMFLAGS_LOOPBACK` | Monitor source (PulseAudio/PipeWire) | `kAudioHardwarePropertyDevicePropertyID` + virtual device |
| Device hot-plug events | `IMMNotificationClient` | PulseAudio subscribe callback / PipeWire registry listener | `AudioObjectAddPropertyListener` |
| Peak metering | `IAudioMeterInformation` | Calculate from PCM buffer | `AudioUnitGetParameter(kAudioMeteringPeak)` |

**Recommended approach**: Use **miniaudio** (single-header, public domain) or **PortAudio** as an abstraction layer:
- Both support WASAPI (Windows), PulseAudio/ALSA/JACK (Linux), CoreAudio (macOS)
- Both support device enumeration, format negotiation, and callback-based capture
- **miniaudio** is simpler to integrate (header-only) but lacks native loopback
- **PortAudio** is mature but requires linking

**Loopback capture challenge**: This is the hardest part. WASAPI loopback is unique to Windows:
- **Linux**: PipeWire/PulseAudio expose "monitor" sources for each sink — straightforward
- **macOS**: Requires a virtual audio device (e.g., BlackHole, Soundflower) or CoreAudio Taps API (macOS 14.2+). This is a **platform limitation**, not a code limitation.

**Effort**: High — complete rewrite of `AudioCapture.cpp`, `AudioUtil.cpp`, `DeviceEventListener.cpp` (~800 lines of platform-specific code)

---

### 3. Audio Resampling — ⚠️ Replacement Needed

| Component | Current (Windows) | Cross-Platform Alternative |
|-----------|-------------------|---------------------------|
| `AudioResampler.cpp/h` | Media Foundation `IMFTransform` + `CResamplerMediaObject` | **libsamplerate** (SRC), **soxr**, or **speexdsp** |

**Recommended**: Use **soxr** (high quality, BSD license, cross-platform, C library) or **libsamplerate** (LGPL).

**Effort**: Medium — replace ~130 lines with ~50 lines using a resampler library API

---

### 4. Opus Encoder — ✅ Already Cross-Platform

`EncoderOpus.cpp/h` uses the Opus library directly (`opus_encoder_create`, `opus_encode`). The Opus library is fully cross-platform and already available via vcpkg on all targets.

**Action needed**: None.

---

### 5. Keyboard Emulation — ⚠️ Platform-Specific + Wayland Limitation

| Component | Current (Windows) | Linux | macOS |
|-----------|-------------------|-------|-------|
| `Keystroke.cpp` | `SendInput()` + VK codes | X11: `XTestFakeKeyEvent()` / `uinput` / Wayland: **blocked** | `CGEventCreateKeyboardEvent()` + `CGEventPost()` |

**Key mapping**: The protocol sends virtual-key codes (Windows VK codes). For cross-platform:
- Define a platform-independent key enum in the protocol (or use Linux input_event codes / macOS virtual keys)
- Map on each platform

**Wayland limitation**: Wayland (default on most modern Linux distros) **does not allow** global keyboard injection for security reasons. Workarounds:
- Use `uinput` kernel module (requires root or `input` group membership)
- Detect Wayland and warn the user / disable keystroke emulation
- Suggest running under X11 session

**Effort**: Medium-High — ~150 lines per platform + protocol key mapping redesign

---

### 6. UI Framework — ⚠️ Major Rewrite Required

| Component | Current (Windows) | Cross-Platform Options |
|-----------|-------------------|----------------------|
| `SoundRemoteApp.cpp` (window, message loop) | Win32 API (`CreateWindowW`, `WndProc`, `GetMessage`) | See below |
| `Controls.cpp` (MuteButton) | Win32 `CreateWindowW(BS_ICON)` | Framework-specific |
| Resources (.rc, icons) | Win32 resource system | Framework-specific |
| Strings (loadStringResource) | Win32 string tables | Framework-specific |

**Recommended cross-platform UI frameworks** (ranked by fit):

| Option | Pros | Cons |
|--------|------|------|
| **wxWidgets** | Native look on each OS, lightweight, C++ | Larger API surface to learn |
| **Qt 6** | Powerful, mature, great docs | Heavy dependency, licensing (LGPL/commercial) |
| **Dear ImGui + GLFW/SDL** | Very lightweight, immediate-mode | Unusual look for a settings-type app, not native |
| **FLTK** | Extremely lightweight, simple | Outdated look |

**Recommendation**: **wxWidgets** — closest to the current native-widget approach, supports all three platforms, relatively light dependency.

The UI is simple (one window with a combo box, two text areas, a button, a progress bar, a menu), so the rewrite is straightforward once the framework is chosen.

**Effort**: High — rewrite ~500 lines of Win32 UI code, but the UI is simple

---

### 7. HTTP / Update Checker — ⚠️ Replacement Needed

| Component | Current (Windows) | Cross-Platform Alternative |
|-----------|-------------------|---------------------------|
| `UpdateChecker.cpp` | WinHTTP API | **libcurl** or **Boost.Beast** (already have Boost) |
| Version detection | `GetFileVersionInfo` (PE resources) | Compile-time version string (CMake `#define`) |

**Recommended**: Use **Boost.Beast** (HTTP client) since Boost is already a dependency. Or use `libcurl` for simplicity.

**Effort**: Low-Medium — ~100 lines to replace

---

### 8. Settings / Configuration — ✅ Already Cross-Platform

`Settings.cpp/h` uses SimpleIni (header-only, cross-platform). No Windows-specific code.

**Action needed**: None.

---

### 9. Build System — ⚠️ Migration Required

| Current | Target |
|---------|--------|
| MSBuild (.vcxproj) + vcpkg MSBuild integration | **CMake** + vcpkg (or CMake + Conan) |

**Recommended**: CMake with vcpkg in manifest mode (vcpkg already supports CMake natively on all platforms).

```cmake
cmake_minimum_required(VERSION 3.20)
project(SoundRemote LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)

find_package(boost_asio REQUIRED)
find_package(boost_json REQUIRED)
find_package(unofficial-simpleini REQUIRED)
find_package(Opus REQUIRED)
# Platform-specific: miniaudio/portaudio, soxr, wxWidgets, etc.
```

**CI/CD**: GitHub Actions matrix strategy:
```yaml
strategy:
  matrix:
    os: [ubuntu-latest, windows-latest, macos-latest]
```

**Effort**: Medium — CMakeLists.txt creation + CI workflow update

---

### 10. Error Handling / Utilities — ⚠️ Minor Changes

| Component | Issue |
|-----------|-------|
| `Util.cpp` | `MessageBoxA/W` → framework-specific dialog |
| `AppMessages.h` | Win32 `WM_APP` messages → framework event system |
| COM initialization (`CoInitializeEx`, `CoUninitialize`) | Remove entirely (not needed on Linux/macOS) |
| `HRESULT` error handling | Replace with platform-independent error types |

**Effort**: Low

---

## Summary Table

| Layer | Current State | Portability | Effort |
|-------|--------------|-------------|--------|
| Network (UDP server/client) | Boost.Asio | ✅ Portable | None |
| Protocol/serialization | Custom binary | ✅ Portable | None |
| Settings (SimpleIni) | Header-only | ✅ Portable | None |
| Opus encoder | Opus library | ✅ Portable | None |
| Clients management | std C++ | ✅ Portable | None |
| Devices logic | Abstract (callbacks) | ✅ Mostly portable | Minor |
| Audio capture | WASAPI (COM) | ❌ Windows-only | **High** |
| Audio resampler | Media Foundation | ❌ Windows-only | **Medium** |
| Device hot-plug events | IMMNotificationClient (COM) | ❌ Windows-only | **High** |
| Keyboard emulation | SendInput (Win32) | ❌ Windows-only | **Medium-High** |
| UI | Win32 API | ❌ Windows-only | **High** |
| HTTP (update check) | WinHTTP | ❌ Windows-only | **Low-Medium** |
| Network address discovery | iphlpapi | ❌ Windows-only | **Low** |
| Build system | MSBuild | ❌ Windows-only | **Medium** |
| CI/CD | windows-2022 runner | ❌ Windows-only | **Low** |

---

## Recommended Cross-Platform Architecture

```
┌─────────────────────────────────────────────────────┐
│                   Shared / Portable                  │
│  Server, Clients, NetUtil, NetDefines, Settings,    │
│  EncoderOpus, Devices (logic), CapturePipe (logic)  │
├─────────────────────────────────────────────────────┤
│              Platform Abstraction Layer              │
│  ┌─────────────┬──────────────┬────────────────┐   │
│  │   Windows   │    Linux     │     macOS      │   │
│  ├─────────────┼──────────────┼────────────────┤   │
│  │ WASAPI      │ PipeWire/    │ CoreAudio      │   │
│  │             │ PulseAudio   │                │   │
│  ├─────────────┼──────────────┼────────────────┤   │
│  │ MF Resampler│ soxr/src     │ soxr/src       │   │
│  ├─────────────┼──────────────┼────────────────┤   │
│  │ SendInput   │ XTest/uinput │ CGEvent        │   │
│  ├─────────────┼──────────────┼────────────────┤   │
│  │ Win32 UI    │ wxWidgets    │ wxWidgets      │   │
│  ├─────────────┼──────────────┼────────────────┤   │
│  │ WinHTTP     │ Boost.Beast  │ Boost.Beast    │   │
│  └─────────────┴──────────────┴────────────────┘   │
└─────────────────────────────────────────────────────┘
```

---

## Key Risks & Challenges

1. **Loopback audio on macOS**: Unlike Windows (WASAPI loopback) and Linux (monitor sources), macOS requires either a virtual audio driver (BlackHole) or the newer CoreAudio Taps API (macOS 14.2+, very recent). This may limit macOS support to newer versions or require users to install a third-party driver.

2. **Wayland keyboard injection**: On modern Linux desktops (GNOME, KDE Wayland sessions), global keyboard emulation is **blocked by design**. The app would need to either:
   - Require X11 session
   - Use `uinput` (requires elevated permissions)
   - Disable keystroke feature on Wayland with a user-facing warning

3. **Audio API fragmentation on Linux**: PulseAudio vs. PipeWire vs. ALSA — most modern distros use PipeWire (with PulseAudio compatibility), but ALSA is still the lowest common denominator.

4. **UI rewrite scope**: The current Win32 UI is simple but deeply integrated with the message loop and COM threading model. Moving to wxWidgets (or any framework) requires restructuring the application lifecycle.

---

## Estimated Effort

| Phase | Description | Time Estimate |
|-------|-------------|---------------|
| 1 | CMake build system + CI matrix | 1-2 days |
| 2 | Audio abstraction (miniaudio/PortAudio + platform loopback) | 5-8 days |
| 3 | Resampler replacement (soxr) | 1 day |
| 4 | Keyboard emulation (XTest/CGEvent + key mapping) | 3-4 days |
| 5 | UI framework (wxWidgets) | 4-6 days |
| 6 | HTTP/update checker (Boost.Beast) | 1 day |
| 7 | Network address discovery | 0.5 days |
| 8 | Testing on all platforms | 3-5 days |
| **Total** | | **~18-28 days** |

---

## Conclusion

**Cross-platform support is fully achievable.** No fundamental architectural blocker exists. The network protocol, Opus encoding, settings, and client management are already portable. The main work involves:

1. Replacing WASAPI with a cross-platform audio library (or platform-specific implementations behind an interface)
2. Replacing Win32 UI with wxWidgets/Qt
3. Replacing WinHTTP with Boost.Beast/libcurl
4. Handling the macOS loopback and Linux Wayland limitations as known platform constraints

The codebase is well-structured with good separation of concerns (domain logic uses callbacks/injection), which makes introducing platform abstraction layers straightforward.