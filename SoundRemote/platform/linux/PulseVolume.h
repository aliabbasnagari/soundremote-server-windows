#pragma once

#include <memory>

class PulseContext;

/// <summary>
/// Volume of the default playback device.
/// </summary>
class PulseVolume {
public:
	explicit PulseVolume(std::shared_ptr<PulseContext> pulse);

	// Return false if there is no device or the sound server rejected the change.

	/// Raises the volume by 5%, up to 100%, and unmutes the device.
	bool raise();
	/// Lowers the volume by 5%.
	bool lower();
	bool toggleMute();

private:
	const std::shared_ptr<PulseContext> pulse_;
};
