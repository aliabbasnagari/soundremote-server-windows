#pragma once

#include "portable/IKeystrokeInjector.h"

/// <summary>
/// Keystroke injection with <c>SendInput</c>.
/// </summary>
class KeystrokeInjectorWin final : public IKeystrokeInjector {
public:
	bool send(const Keystroke& keystroke) override;
};
