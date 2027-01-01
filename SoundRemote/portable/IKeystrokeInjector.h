#pragma once

class Keystroke;

/// <summary>
/// Keyboard shortcut injection. One implementation per platform: SendInput on Windows,
/// XTest or libei on Linux, CGEvent on macOS.
/// </summary>
struct IKeystrokeInjector {
	virtual ~IKeystrokeInjector() = default;

	/// <summary>
	/// Presses the modifiers and the key of the keystroke, then releases them in reverse order.
	/// </summary>
	/// <returns>
	/// False if there is no such key on this computer or the system rejected the input.
	/// </returns>
	virtual bool send(const Keystroke& keystroke) = 0;
};
