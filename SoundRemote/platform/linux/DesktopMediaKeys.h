#pragma once

#include <functional>
#include <memory>
#include <string>

#include "portable/IKeystrokeInjector.h"

class MediaPlayers;
class PulseVolume;

/// <summary>
/// Keystrokes for sessions where keys can't be simply pressed, like Wayland. Does what the media
/// and volume keys are for without pressing them, and passes the other keys on.
/// </summary>
class DesktopMediaKeys final : public IKeystrokeInjector {
public:
	/// Receives messages for the user about keystrokes that failed after <c>send</c> returned.
	using Report = std::function<void(const std::string& message)>;

	/// <param name="volume">Handles the volume keys.</param>
	/// <param name="players">Handles the media keys. Can be <c>nullptr</c>.</param>
	/// <param name="otherKeys">Gets all other keystrokes. Can be <c>nullptr</c>.</param>
	DesktopMediaKeys(std::unique_ptr<PulseVolume> volume, std::unique_ptr<MediaPlayers> players,
		std::unique_ptr<IKeystrokeInjector> otherKeys, Report report);
	~DesktopMediaKeys() override;

	bool send(const Keystroke& keystroke) override;

	/// <summary>
	/// The player command for a virtual-key code.
	/// </summary>
	/// <returns>MPRIS method or <c>nullptr</c> if it isn't a media key.</returns>
	static const char* playerCommand(int vkCode);

private:
	const std::unique_ptr<PulseVolume> volume_;
	const std::unique_ptr<MediaPlayers> players_;
	const std::unique_ptr<IKeystrokeInjector> otherKeys_;
	const Report report_;
};
