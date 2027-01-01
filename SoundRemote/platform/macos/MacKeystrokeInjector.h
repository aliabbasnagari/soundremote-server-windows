#pragma once

#include <functional>
#include <string>

#include "portable/IKeystrokeInjector.h"

/// <summary>
/// Presses keys with CoreGraphics events. The user has to allow it in the system settings, which
/// is requested when the first keystroke arrives.
/// </summary>
class MacKeystrokeInjector final : public IKeystrokeInjector {
public:
	/// <param name="report">Called with what the user should know.</param>
	explicit MacKeystrokeInjector(std::function<void(const std::string& text)> report);

	// IKeystrokeInjector

	bool send(const Keystroke& keystroke) override;

private:
	bool isAllowed();

	const std::function<void(const std::string& text)> report_;
	bool permissionRequested_ = false;
};
