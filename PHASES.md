# PHASES.md — Cross-Platform Port Plan for SoundRemote Server

This document breaks the port described in `PORT_DOC.md` into detailed, sequential phases.
Each phase lists concrete steps, deliverables, and **DECISION** markers where your input is
required before proceeding. Answer the decisions in order — later phases depend on earlier ones.

---

## Phase 0 — Decisions & Preparation (before any code)

Goal: lock in all technology choices so later phases don't need rework.

### Steps
1. Review all decision points listed below (D1–D8) and answer them.
2. Create a `cross-platform/` working branch (or a sibling repo) — do not break the existing
   VS2022 build until Phase 4 (build-system migration).
3. Set up the dev toolchains on your machine(s):
   - Windows: VS2022 + vcpkg (already present)
   - Linux: gcc/clang 12+, CMake 3.20+, vcpkg or distro packages, PipeWire/PulseAudio headers
   - macOS: Xcode CLT, CMake, vcpkg or Homebrew, (optionally BlackHole for loopback testing)

### Decisions needed

**D1 — UI framework.** PORT_DOC recommends **wxWidgets** (native look, lightweight, C++).
Alternatives: Qt 6 (heavier, LGPL/commercial), Dear ImGui + GLFW/SDL (non-native look),
FLTK (dated look).
→ **Your call: wxWidgets, Qt, ImGui, FLTK, or something else?**

**D2 — Audio backend.** Two viable strategies:
- **(a) Abstraction library**: miniaudio (header-only, simple; loopback still needs platform work)
  or PortAudio (mature, requires linking; no built-in loopback either).
- **(b) Platform-specific backends behind one interface**: keep WASAPI on Windows, write
  PipeWire/PulseAudio backend for Linux, CoreAudio backend for macOS.
  More work, but full control (loopback, metering, hot-plug) with no library gaps.
→ **Your call: (a) miniaudio, (a) PortAudio, or (b) platform backends?**
  *(If unsure, (b) preserves current Windows behavior exactly and gives best loopback support.)*

**D3 — Linux audio API target.** PipeWire (modern default, PulseAudio-compatible API),
PulseAudio directly, or ALSA (lowest common denominator, no monitor-source ergonomics)?
→ **Your call: PipeWire, PulseAudio, or ALSA?** (Recommendation: PipeWire via its
PulseAudio-compat API — covers most distros with one code path.)

**D4 — Resampler library.** **soxr** (LGPL-2.1+, high quality) vs **libsamplerate** (BSD-2) vs
**speexdsp**.
→ **Your call: soxr, libsamplerate, or speexdsp?** (Recommendation: soxr.)

**D5 — HTTP client for update checker.** **Boost.Beast** (Boost already a dependency, but
pulls in SSL libs) vs **libcurl** (ubiquitous, easy).
→ **Your call: Boost.Beast or libcurl?**

**D6 — macOS loopback strategy.** macOS has no WASAPI-style loopback. Options:
- **(a) Bundle/require a virtual audio device** (BlackHole — open source, widely used).
  User installs it once; app detects it as a capture device. Works on all macOS versions.
- **(b) CoreAudio Taps API** (macOS 14.2+ only). No user install needed, but limits OS support
  and is newer/finickier.
- **(c) Both**: Taps on 14.2+, fall back to BlackHole-style device requirement on older OS.
→ **Your call: (a), (b), or (c)?** And what's the minimum macOS version you'll support?

**D7 — Wayland keyboard-emulation policy.** Global key injection is blocked on Wayland. Options:
- **(a)** Detect Wayland, disable the keystroke feature with a clear in-app warning.
- **(b)** Require users to run an X11 session.
- **(c)** Implement `uinput`-based injection (needs `input` group membership or root; works
  on Wayland but is a security/permissions hurdle).
→ **Your call: (a), (b), (c), or a combination (e.g. a + c)?**
  *(Later replaced by the RemoteDesktop portal, see the status of Phase 4.)*

**D8 — Key-protocol change & Android client compatibility.** The current protocol sends Windows
VK codes. For cross-platform we must define a platform-independent key set. Options:
- **(a)** Introduce an abstract key enum (e.g., USB HID usage codes) in the protocol, mapped
  per-platform on the server; **requires an Android client update**.
- **(b)** Keep VK codes on the wire and translate them per-platform on the server
  (zero client changes, but mapping table is Windows-centric and leaks platform detail).
→ **Your call: (a) new protocol enum (+ Android client work), or (b) VK translation layer?**
  *(If (a): do you want a protocol version bump / negotiation so old clients still connect?)*

---

## Phase 1 — Build System: MSBuild → CMake (est. 1–2 days) — ✅ COMPLETE

> Status: Complete. CI matrix green on all four legs (Windows/MSVC, Linux GCC, Linux
> Clang, macOS); `Tests` pass on Windows via CMake (ctest); Windows exe uploaded as
> artifact. Landed on `cross-platform`: `CMakeLists.txt` (soundremote_core static lib +
> SoundRemote exe + gtest-based Tests target; non-Windows stub), `CMakePresets.json`,
> `gtest` in the vcpkg manifest, `SoundRemote/platform/StubMain.cpp`,
> `.github/workflows/cmake.yml`.
> Notes:
> - Per the "VS build untouched until Phase 2" decision, sources were NOT moved into
>   portable/ + platform/win yet — CMake compiles the existing layout as-is.
> - soxr / wxWidgets / Boost.Beast are intentionally NOT in vcpkg.json yet; each is added
>   in the phase that first uses it (keeps Phase 1 CI lean).
> - vcpkg uses default dynamic triplets (x64-windows etc.) for dev/CI; static linkage /
>   packaging is a Phase 7 decision.
> - CI Windows leg compiles with the VS2026 toolset (windows-latest image no longer ships
>   VS2022; separate `windows-x64-ci` preset). The local `windows-x64` preset (VS2022)
>   has not been run on the dev machine yet — recommended sanity check, non-blocking.

Goal: one codebase builds on all three OSes with the same source tree.

### Steps
1. Create top-level `CMakeLists.txt` (C++20, `cmake_minimum_required(VERSION 3.20)`).
2. Add `CMakePresets.json` for Windows/MSVC, Linux/GCC+Clang, macOS/Clang configurations.
3. Keep vcpkg manifest mode: extend `vcpkg.json` with the Phase-0 choices
   (e.g. `soxr`, `wxwidgets`, `boost-beast` or `curl`, chosen audio lib).
4. Structure the project:
   ```
   SoundRemote/
     portable/     # Server, Clients, NetUtil, Settings, EncoderOpus, domain logic
     platform/
       win/        # WASAPI, MF resampler, SendInput, Win32 UI, WinHTTP  (initially just #include existing files)
       linux/
       macos/
   ```
   In this phase, the Windows target compiles the *existing* .cpp files under `platform/win`
   so the VS build keeps working bit-for-bit while CMake grows.
5. Get `cmake --build` producing a working Windows exe; run the existing test suite
   (`Tests/`) against it.
6. Add `.gitignore` entries for CMake out-of-source builds and vcpkg `buildtrees/`.
7. Set up GitHub Actions matrix workflow (build-only for now):
   `ubuntu-latest`, `windows-latest`, `macos-latest`, vcpkg caching.

### Deliverable
- Windows builds identically via CMake; Linux/macOS configure successfully (may not link yet —
  use a stub `platform/{linux,macos}` with `#error`-free no-op implementations so CI goes green
  incrementally).

### Checkpoint
- ✅ `Tests/` passes on Windows via CMake.
- ✅ CI matrix green (stub builds on Linux/macOS acceptable).

---

## Phase 2 — Platform Abstraction Layer + Portable Cleanup (est. 2–3 days) — ✅ COMPLETE

> Status: Started. Decision: the portable/ + platform/ directory reorg is deferred to
> Phase 3 (when platform backends force splitting the mixed files); Phase 2 de-Windowsifies
> shared code in place, and new interface headers land under SoundRemote/portable/ from day one.
> Steps done so far: step 1 (interfaces `IAudioCaptureBackend`/`IDeviceEvents`,
> `IResampler`, `IKeystrokeInjector`, `IHttpFetcher`, `IMessageBox` under
> `SoundRemote/portable/`, plus portable `Audio::Format` moved out of the Windows-only
> `AudioUtil.h` into `portable/AudioFormat.h`; compile-checked by a new header test on
> Windows and by the non-Windows stub build), step 2 (portable getLocalAddresses via
> getifaddrs behind #ifdef), step 3 (`Util` delegates showError/showInfo to an injectable
> `IMessageBox`: Win32 default on Windows - behavior-identical to the old MessageBoxA/W
> calls including the ANSI conversion for `showError(const std::string&)` - no-op default
> elsewhere; `Util::setMessageBox()` is the Phase 5 injection point; new behavior test in
> `UtilTest`; `Util.h` is now Windows-free and compile-checked by the stub build), and
> step 7 (CMake-generated version.h).
> Step 4 is already satisfied in substance: `CoInitializeEx` appears only in
> `AudioCapture.cpp`/`AudioUtil.cpp` (Windows-only TUs); no shared startup code touches COM.
> Formal confinement to `platform/win` happens with the Phase 3 reorg.
> Step 5 partially done: `Audio::Compression` + the `Audio::Opus` constants moved out of the
> Windows-only `AudioUtil.h` into zero-dependency `portable/AudioCodec.h`, so `NetUtil.h`
> and `Clients.h` no longer pull in `mmdeviceapi.h` (they remain non-portable only via the
> asio includes in `NetDefines.h`, which Phase 6/D5 resolves). `Audio::Error` moved to
> `portable/AudioError.h` and `EncoderOpus.cpp` is now fully portable: it throws
> `Audio::Error` with an operation tag instead of `processError`/`Location`, preserving the
> `asioEventLoop` catch behavior (Audio::Error = show + recover; std::exception = exit).
> The HRESULT-flavored helpers (`throwOnError`/`exitOnError`/`processError`, `Location`)
> remain for the capture/resampler paths; the `platform::Error` scheme lands with the
> Phase 3 backend rework.
> Step 6: the portable mechanism is already defined - `IDeviceEvents` (step 1) replaces the
> three device `WM_APP` messages, including the heap-allocated-wstring-via-LPARAM pattern.
> Rewiring `DeviceEventListener` (COM), `UpdateChecker` (UPDATE_CHECK) and the
> `SoundRemoteApp` WndProc requires UI-thread marshalling, so it lands in Phase 5 with the
> UI framework; a standalone event bus built now would be thrown away there.
> Note: `IFileDialog` intentionally not defined - the UI has no file dialogs and
> wxWidgets (Phase 5) covers them.

Goal: define the interfaces every platform implements, and de-Windowsify shared code.

### Steps
1. Define header-only or thin interfaces (pure virtual or std::function-based):
   - `IAudioCaptureBackend` — device enumeration, open/stop capture, peak metering,
     hot-plug callbacks (matches the existing `EndpointDevice.h` / `Devices.cpp` callback style).
   - `IResampler` — `configure(inFmt, outFmt)`, `process(in, out)`.
   - `IKeystrokeInjector` — `sendKey(key, pressed)`.
   - `IHttpFetcher` — `get(url) -> body`.
   - `IFileDialog`/`IMessageBox` (only if the UI needs them before Phase 5; wxWidgets covers these).
2. Replace `NetUtil.cpp::getLocalAddresses()` (`iphlpapi.h`/`GetIpAddrTable`) with a portable
   implementation: `getifaddrs()` on Linux/macOS, keep `GetIpAddrTable` (or the same
   getifaddrs approach) on Windows behind `#ifdef`.
3. Replace `Util.cpp` `MessageBoxA/W` calls with the `IMessageBox` interface (temporarily
   Win32 impl, no-op impl elsewhere until Phase 5).
4. Remove COM lifecycle (`CoInitializeEx`/`CoUninitialize`) from shared startup code;
   confine it to `platform/win` init.
5. Replace `HRESULT`-flavored error handling in shared code with a small
   `platform::Error` / `std::optional`+`std::error_code` scheme.
6. Convert `AppMessages.h` `WM_APP` messaging into a portable event/callback mechanism
   (Boost.Signals2 is available via Boost; or simple `std::function` listeners).
7. Compile-time version define: move version from PE resources to a CMake-generated
   `version.h` (`SOUNDERMOTE_VERSION_MAJOR/MINOR/PATCH`).

### Deliverable
- Zero Windows-specific symbols in anything under `portable/`.
- Interfaces compile and link on all three platforms (stub impls fine).

### Checkpoint
- ✅ Windows exe still fully functional (regression pass).
- ✅ Shared code has no `windows.h`, COM, or Win32 types.

---

## Phase 3 — Audio Capture & Resampler Backends (est. 6–9 days — the big one) — 🔄 IN PROGRESS

> Status: Started. First increment is a pure reorg (no behavior change): created
> `platform/win/` and moved the Windows-only implementation classes into it -
> `AudioCapture.{h,cpp}`, `AudioResampler.{h,cpp}`, `DeviceEventListener.{h,cpp}` - and moved
> `EndpointDevice.h` to `portable/` (a portable type the portable interfaces depend on).
> Both build systems updated (CMakeLists.txt, SoundRemote.vcxproj + filters).
>
> Second increment: the capture/resampler inversion (Windows behavior preserved by design):
> - Interface refinement: `IAudioCaptureBackend` is now capture-only (startCapture with an
>   `onPcm` callback, stopCapture, resampleRequired, capturedFormat, getPeakValue); device
>   enumeration/hot-plug moved to a new `IDeviceEnumerator` (with `DeviceFlow`/`IDeviceEvents`)
>   - the two concerns have different consumers (CapturePipe vs Devices/UI) and different
>   lifetimes; no implementors existed yet, so the split is ripple-free. `IResampler` unchanged.
> - `AudioCapture` (platform/win) implements `IAudioCaptureBackend`: the coroutine capture loop
>   became a timer-driven callback loop (steady_timer on the io_context thread; `onPcm` invoked
>   synchronously - same thread, same lockstep handoff as the old coroutine yield/resume);
>   `CaptureCoroutine`/`AwaitableTimer`/driver-coroutine machinery deleted; device open moved
>   from the ctor to `startCapture` (called from the same posted io_context lambda, so the
>   observable timing is unchanged); `getPeakValue` guards against a pre-start call.
> - `AudioResampler` (platform/win) implements `IResampler`: ctor/configure take portable
>   `Audio::Format`s (WAVEFORMATEXTENSIBLE creation/conversion now in the new header-only
>   `platform/win/WaveFormatUtil.h`, shared with AudioCapture); `process` appends resampled
>   PCM to a `std::vector<char>` instead of writing into the pipe's streambuf (one extra
>   small copy per buffer).
> - `CapturePipe` (shared) now depends only on `IAudioCaptureBackend` + `IResampler`; the
>   backend and a `ResamplerFactory` are injected by `SoundRemoteApp` (DI keeps shared code
>   free of platform headers - CapturePipe.cpp no longer includes any Windows header).
>   `PipeCoroutine` deleted; `start()` throws if the backend reports a failed start.
> - `EncoderOpus.h`/`Server.h` now include `portable/AudioCodec.h` instead of `AudioUtil.h`.
> Third increment: the Windows regression pass validated the capture inversion (loopback and
> mic capture, hot-plug, peak metering, resampling on a 44.1 kHz/mono device, mute/client
> toggles - user-verified, CI green). Per D4 the shared `SoxrResampler` (`audio/`) is now the
> only resampler: soxr (HQ quality, dither disabled - the signal is re-quantized by the lossy
> encoder) does rate/format conversion; nearest-channel upmix and averaged downmix run around
> it because soxr resamples a fixed channel count (both replaced in the fourth increment).
> The MF `AudioResampler` and its header test are deleted; Windows and every other platform
> now resample identically. `AudioUtil.cpp` splits and the `Devices`/UI rewiring onto
> `IDeviceEnumerator` come with Phase 5.
>
> Fourth increment: fixes to the two increments above, and the Linux backend.
> - Surround downmix: the averaged downmix dropped the right front channel of 5.1/7.1 devices.
>   `SoxrResampler` now mixes by speaker position (ITU-R BS.775: center and surrounds at -3 dB,
>   LFE dropped, clipped rather than wrapped). The layout travels in `Audio::Format::channelMask`.
> - Latency: soxr's default engine holds back ~21 ms at 44.1 kHz and emits in bursts. The
>   variable-rate engine (`SOXR_VR`, used with a fixed ratio) holds ~5 ms at the same quality.
> - Capture timer: an already expired timer could call into a destroyed `AudioCapture` when the
>   device was switched. The new `common/PeriodicTimer.h` guarantees no call after `stop`. It
>   also counts from the capture start, so opening a slow device no longer causes a burst of
>   silence. `IAudioCaptureBackend` now requires every backend to stay silent after `stopCapture`.
> - `CapturePipe`, `Server`, `Devices`, `Keystroke` and `Settings` build on every platform, and
>   the test suite runs on every CI leg (before, only Windows ran it). `Keystroke` injection is
>   split from `Keystroke` into the platform folders (finished in Phase 4).
> - `platform/linux/`: capture, device list and hot-plug over the PulseAudio client API, which
>   PipeWire implements too (D3). Playback devices are identified by their monitor source. The
>   sound server converts to 48 kHz/16-bit/stereo itself, so soxr isn't used on Linux.
> - `LinuxMain.cpp` is a command-line app without a window: it streams to the Android client. The
>   window comes with Phase 5.
>
> Tested by script on PulseAudio 17 and PipeWire 1.6 with virtual devices and a simulated client.
> **Still to test by hand:** Windows regression pass (switch devices while streaming, a 5.1/7.1
> device, a 44.1 kHz device), and Linux with real hardware and the Android app.
>
> Fifth increment: macOS capture (steps 9-12). **Written without a Mac and not run on one yet.**
> - `app/`: the Linux server became `AppServer`, shared with macOS. It and the two programs (the
>   former `LinuxMain.cpp` and `LinuxGuiMain.cpp`) get what differs from a `Platform`, implemented
>   in `platform/linux` and `platform/macos`. The comparison of device lists for hot-plug is
>   shared too (`SnapshotDeviceEnumerator`).
> - `platform/macos/`: on macOS 14.2+ playback devices are captured with a process tap inside a
>   private aggregate device (`ProcessTap`). Before that, loopback devices like BlackHole are
>   listed as the playback devices. If there is none, the app explains it and selects nothing,
>   rather than the microphone.
> - Audio arrives as float32 at the rate of the device, soxr converts it. If the rate changes
>   (Bluetooth headsets do it when their microphone is used), the capture is restarted.
> - `Server` no longer exits when a packet can't be sent because there is no network. macOS also
>   reports that while the Local Network permission is missing.
>
> **Not started:** the latency measurements of step 14.

Goal: working audio capture + resampling + Opus encode on all three platforms.
Order within phase: Windows first (preserve behavior), then Linux, then macOS.

### Steps — Windows (1–2 days)
1. Move WASAPI code from `AudioCapture.cpp`, `AudioUtil.cpp`, `DeviceEventListener.cpp`
   into `platform/win/`, adapted to implement `IAudioCaptureBackend`.
2. Keep Media Foundation resampler *or* switch it to soxr (your D4 choice) — pick one path
   now so Windows/Linux/macOS behave identically.
3. Verify: loopback capture, mic capture, device hot-plug, peak metering, resampling.

### Steps — Linux (2–4 days, per D2/D3)
4. Implement device enumeration (sinks + monitor sources for loopback).
5. Implement capture callback (PulseAudio/PipeWire stream callbacks; ALSA if chosen).
6. Implement hot-plug via registry/context subscribe callbacks.
7. Compute peak metering from PCM buffers (no native API). Done in `PulseAudioCapture`
   and `CoreAudioCapture`.
8. Wire in the existing `EncoderOpus.cpp` (unchanged). No resampler: the sound server converts.

### Steps — macOS (2–3 days, per D2/D6)
9. Implement CoreAudio device enumeration (input devices + chosen loopback strategy from D6:
   Taps API and/or BlackHole device detection).
10. Implement capture via AudioQueue or AudioUnit (render callback → ring buffer).
11. Implement hot-plug via `AudioObjectAddPropertyListener`.
12. Wire resampler + Opus encoder.

### Steps — Integration (1 day)
13. Unify capture format negotiation: all backends deliver float32/s16 PCM at device rate;
    shared code decides when soxr kicks in (only when rate/format differs from Opus target).
14. Latency check: measure end-to-end capture→network latency on each platform; document.

### Deliverable
- `SoundRemote` streams audio from all three platforms to the existing Android client.

### Checkpoint
- ✅ On each OS: enumerate devices, capture loopback + mic, stream to Android, verify audio.
- ⚠️ If macOS loopback (D6) proves problematic, fall back to mic-only capture on macOS and
  flag it in the README before continuing.

---

## Phase 4 — Keystroke Emulation (est. 3–4 days) — 🔄 IN PROGRESS

> Status: Windows and Linux done (steps 2, 3, 5). macOS (step 4) is written, not run on a Mac yet.
> - macOS: `MacKeystrokeInjector` posts CoreGraphics events. Win is Command and Alt is Option.
>   Letters are looked up in the current layout. The Accessibility permission is requested when
>   the first shortcut arrives. macOS has no key for "stop playback" and the browser keys.
> - `Server` only reports keystrokes, the app passes them to an `IKeystrokeInjector`. Windows:
>   `KeystrokeInjectorWin`, the same `SendInput` code as before.
> - Linux/X11: `X11KeystrokeInjector` uses XTest. `X11KeyMap.h` translates the virtual-key codes
>   of the protocol; it covers every key of the Android client. A key is looked up by its symbol
>   in the active keyboard layout, or by its place on a US keyboard if the layout doesn't have it
>   (e.g. Latin letters on a Russian layout), which is also what Windows does. Numpad digits work
>   regardless of Num Lock.
> - Linux/Wayland (D7), detected by `XDG_SESSION_TYPE` and `WAYLAND_DISPLAY`: `DesktopMediaKeys`
>   handles media keys with MPRIS (`MediaPlayers`) and volume keys through the sound server
>   (`PulseVolume`), without permissions. `PortalKeystrokeInjector` handles the rest: it asks for
>   permission with the RemoteDesktop portal (`RemoteDesktopPortal`) at the first shortcut and
>   presses keys on a virtual keyboard with libei (`EiKeyboard`). The same key lookup as on X11,
>   because libei provides the layouts. `NotifyKeyboardKeysym` of the portal isn't used: GNOME
>   drops symbols that the active layout doesn't have, and presses numpad digits with Shift.
> - libei is optional at build time. Without it, or without the portal (wlroots desktops), only
>   media and volume keys work on Wayland. They also work without a desktop session.
> - Step 1 (D8, abstract key enum) isn't done. Virtual-key codes stay on the wire, so the current
>   Android client works unchanged.
> - The X11 tests run on a virtual X server in CI and are skipped elsewhere by default.
>
> **Still to test by hand:** shortcuts from the Android app on Windows, and on Linux in an X11
> session of a real desktop (media keys are handled by the desktop environment there), and on
> GNOME and KDE Wayland desktops with their permission dialogs.

Goal: keyboard shortcuts from Android clients injected on all platforms.

### Steps
1. (Per D8) If new protocol enum chosen: add abstract key enum to `NetDefines.h`/
   `NetUtil` packet format, with a translation table Windows-VK → abstract → target-native,
   and a protocol version negotiation if old clients must still work.
2. Windows: wrap existing `SendInput` code in `platform/win` impl of `IKeystrokeInjector`
   (VK pass-through, near-zero work).
3. Linux:
   - X11 path: `XTestFakeKeyEvent` (X11 headers; only load when not Wayland).
   - Per D7: Wayland detection (check `XDG_SESSION_TYPE`/`WAYLAND_DISPLAY`) →
     disable feature + warn, uinput impl, or instruct X11 session.
4. macOS: `CGEventCreateKeyboardEvent` + `CGEventPost`; handle accessibility permission
   (prompt user, detect `AXIsProcessTrusted`).
5. Map the shortcuts actually used by the Android client (volume, play/pause, etc.) on each
   platform; make the mapping table data-driven (INI or code table) for easy extension.

### Deliverable
- Keystroke feature works on Windows, Linux (X11 and Wayland), macOS; graceful degradation on
  Wayland desktops without the RemoteDesktop portal.

### Checkpoint
- ✅ From Android: play/pause, volume ±, mute reach each platform.
- ✅ Wayland session without keyboard access shows a clear message instead of silently failing.

---

## Phase 5 — UI Rewrite (est. 4–6 days) — 🔄 IN PROGRESS

> Status: the wxWidgets window works on Linux and is built for macOS (`SoundRemote.app`, not run on
> a Mac yet). Windows still uses the Win32 one.
> - Linux has two programs: `SoundRemote` (terminal, no GUI libraries, for headless computers) and
>   `SoundRemote-gui`. Both are thin layers over `AppServer`, which reports what happens with
>   callbacks.
> - `ui/wx/MainWindow` has no platform code and doesn't know about the server, so macOS uses it too.
>   The server runs on its own thread and reaches the window with `CallAfter`.
> - Differences from Windows: the key list is called "Activity" and shows messages too, and errors
>   the server recovers from go there instead of a dialog. No update check yet (Phase 6).
> - No tray icon and no automated GUI tests.

Goal: replace Win32 UI (`SoundRemoteApp.cpp`, `Controls.cpp`, `.rc` resources) with the
Phase-0 chosen framework (D1; recommendation wxWidgets).

### Steps
1. Scaffold the new main window per framework: device combo box, local-IP display,
   connected-clients text area, activity/peak progress bar, mute/sound toggle button,
   app menu (About, Check for Updates, Settings).
2. Replace `SoundRemoteApp.cpp`'s message loop + `WndProc` with the framework's event loop;
   keep the server/network code running on its existing Boost.Asio threads; marshal UI
   updates via the framework's thread-safe post mechanism (e.g. `wxCallAfter` /
   `wxQueueEvent`).
3. MuteButton (icon toggle): replace with framework toggle button + icon resources
   (convert existing .ico assets to PNG/SVG per framework conventions).
4. Replace Win32 string tables (`loadStringResource`) with the framework's localization or a
   simple embedded strings table.
5. Error dialogs (`Util.cpp`) → framework dialogs.
6. Remove `platform/win` Win32 UI files; single UI codebase for all platforms.
7. App lifecycle: single-instance handling (was via Win32 mutex/window class), tray icon
   if desired (framework support varies — decide: keep or drop tray feature).

### Deliverable
- Identical feature set, one UI codebase, native look on all three OSes.

### Checkpoint
- ✅ Full UI regression on all platforms: device switching, mute toggle, client list,
   peak meter animation, update checker dialog, settings persistence.

---

## Phase 6 — Update Checker & Misc Platform Services (est. 1 day)

Goal: replace WinHTTP update check and remaining OS services.

### Steps
1. Implement `IHttpFetcher` per D5 (Boost.Beast or libcurl); fetch GitHub
   `releases/latest`, parse tag with Boost.JSON (already a dependency — replaces any
   WinHTTP+custom parsing).
2. Compare against the Phase-2 compile-time `version.h`; surface "update available" via UI.
3. Config file location: keep SimpleIni, but pick per-OS paths —
   Windows `%APPDATA%`, Linux `~/.config/soundremote/`, macOS `~/Library/Application
   Support/SoundRemote/`.

### Checkpoint
- ✅ Update check works on all three platforms; settings persist across restarts.

---

## Phase 7 — Packaging & Distribution (est. 2–3 days)

Goal: shippable installers/artifacts per platform.

### Steps
1. Windows: keep NSIS/Inno (or add) — bundle vcredist if needed; code-signing decision.
2. Linux: AppImage (best portability) and/or `.deb`; note the Wayland keystroke caveat in
   docs; ship `udev`/permissions guidance if uinput path chosen in D7.
3. macOS: `.dmg` with signed + notarized app (Apple Developer account required — decision:
   do we sign/notarize, or ship unsigned with Gatekeeper instructions?); if D6 = BlackHole,
   include install instructions or a bundled helper.
4. CI: extend the Phase-1 GitHub Actions matrix to upload artifacts for all three platforms
   on tag pushes.

### Checkpoint
- ✅ One `git push` + tag → downloadable, runnable artifact for Win/Linux/macOS.

---

## Phase 8 — Testing & Hardening (est. 3–5 days)

### Steps
1. Unit tests (extend `Tests/`): protocol serialization, key mapping table, resampler,
   settings, version compare — run on all platforms in CI.
2. Integration/manual test matrix:
   | | Windows 10/11 | Linux (PipeWire, X11, Wayland) | macOS (min version, latest) |
   |---|---|---|---|
   | Loopback capture | | | |
   | Mic capture | | | |
   | Hot-plug devices | | | |
   | Keystrokes | | | |
   | Update check | | | |
3. Long-run stability: 1-hour streaming soak test per platform (memory, handle leaks).
4. Document known limitations in README (macOS loopback requirement, Wayland keystroke,
   minimum OS versions).

### Checkpoint
- ✅ Test matrix green (or documented limitations accepted by you).

---

## Phase 9 — Release (est. 0.5 days)

1. Final version bump, CHANGELOG, tag.
2. Publish release artifacts (from Phase 7 CI) to GitHub Releases.
3. Update Android client if D8 = new protocol enum (coordinate release order: server first,
   with backward compatibility, or simultaneous).

---

## Decision Summary (fill these in to start)

| # | Topic | Options | Recommendation | Your answer |
|---|-------|---------|----------------|-------------|
| D1 | UI framework | wxWidgets / Qt6 / ImGui / FLTK | wxWidgets | ✅ wxWidgets |
| D2 | Audio backend strategy | miniaudio / PortAudio / platform backends | platform backends | ✅ platform backends |
| D3 | Linux audio API | PipeWire / PulseAudio / ALSA | PipeWire (PA-compat) | ✅ PipeWire (PA-compat) |
| D4 | Resampler | soxr / libsamplerate / speexdsp | soxr | ✅ soxr |
| D5 | HTTP client | Boost.Beast / libcurl | (either fine) | ✅ Boost.Beast |
| D6 | macOS loopback | BlackHole / CoreAudio Taps (14.2+) / both | both | ✅ both |
| D7 | Wayland keystrokes | disable+warn / require X11 / uinput | disable+warn | ✅ changed: media and volume directly, other keys through the RemoteDesktop portal; disable+warn without it |
| D8 | Key protocol | new abstract enum (+Android work) / VK translation | new enum w/ versioning | ✅ new enum w/ versioning |

**Also confirmed:**
- [x] Minimum macOS version to support: **12** (BlackHole loopback path; Taps API enabled on 14.2+)
- [x] Minimum Windows version to support: **keep Win7+**
- [x] Repo structure: **same repo, work on `cross-platform` branch** (VS build untouched until Phase 2)
- [x] Platform priority: **all platforms, Windows → Linux → macOS order within Phase 3**

Total estimate: **~22–35 days** part-time, following Phases 0→9 in order.