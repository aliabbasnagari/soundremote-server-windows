#pragma once

#include <string>

#include "portable/IKeystrokeInjector.h"

/// <summary>
/// Keystroke injection with the XTest extension of the X server.
/// <para>
/// Connects to the server for every keystroke. It takes about a millisecond, and the keyboard
/// layout is always the current one without having to process X11 events.
/// </para>
/// </summary>
class X11KeystrokeInjector final : public IKeystrokeInjector {
public:
	/// <param name="displayName">X server to use, empty for the one in DISPLAY.</param>
	explicit X11KeystrokeInjector(std::string displayName = {});

	/// <summary>
	/// Checks that the X server accepts connections and supports XTest.
	/// </summary>
	bool isAvailable() const;

	bool send(const Keystroke& keystroke) override;

private:
	const std::string displayName_;
};
