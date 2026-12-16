#pragma once

/// <summary>
/// Keyboard shortcut injection. One implementation per platform: SendInput on Windows,
/// XTest/uinput on Linux, CGEvent on macOS.
/// </summary>
struct IKeystrokeInjector {
	virtual ~IKeystrokeInjector() = default;

	/// <summary>
	/// Sends a key event.
	/// </summary>
	/// <param name="key">
	/// Platform-independent key code. Today this is the protocol's virtual-key code;
	/// Phase 4 (decision D8) replaces it with an abstract key enum negotiated with clients.
	/// </param>
	/// <param name="pressed">True for key down, false for key up.</param>
	virtual void sendKey(const int key, const bool pressed) = 0;
};