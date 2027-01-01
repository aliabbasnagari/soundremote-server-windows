#pragma once

#include <string>

#include <CoreAudio/CoreAudio.h>

/// <summary>
/// Makes audio played by all programs available as a recording device that only this process sees.
/// Needs macOS 14.2.
/// </summary>
class ProcessTap {
public:
	/// <param name="playbackDevice">The playback device to capture.</param>
	/// <exception cref="Audio::Error">Thrown if macOS doesn't allow it.</exception>
	explicit ProcessTap(AudioObjectID playbackDevice);
	~ProcessTap();
	ProcessTap(const ProcessTap&) = delete;
	ProcessTap& operator=(const ProcessTap&) = delete;

	/// The device to record from.
	AudioObjectID device() const { return device_; }

	/// <summary>
	/// Checks if the user allowed to capture audio. If not, there is only silence. macOS asks the
	/// user when the device is used for the first time, so call it after that.
	/// </summary>
	bool isAllowed() const;

private:
	void destroy();

	AudioObjectID tap_ = kAudioObjectUnknown;
	AudioObjectID device_ = kAudioObjectUnknown;
};
