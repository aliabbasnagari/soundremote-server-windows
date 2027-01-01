#pragma once

#include <functional>
#include <memory>
#include <span>
#include <string>

#include <boost/asio/io_context.hpp>

#include "portable/AudioFormat.h"
#include "portable/IAudioCaptureBackend.h"

/// <summary>
/// Captures audio from a CoreAudio device. Playback devices are captured with a
/// <c>ProcessTap</c>, or before macOS 14.2 from the input of a loopback device. Delivers stereo
/// float samples at the sample rate of the device.
/// </summary>
class CoreAudioCapture final : public IAudioCaptureBackend {
public:
	/// <param name="restart">
	/// Called from <c>ioContext</c> if the capture has to be started again. Can destroy this
	/// object.
	/// </param>
	/// <param name="report">Called from <c>ioContext</c> with what the user should know.</param>
	CoreAudioCapture(boost::asio::io_context& ioContext, std::function<void()> restart,
		std::function<void(const std::string& text)> report);
	~CoreAudioCapture() override;

	CoreAudioCapture(const CoreAudioCapture&) = delete;
	CoreAudioCapture& operator=(const CoreAudioCapture&) = delete;

	// IAudioCaptureBackend

	bool startCapture(
		const std::wstring& deviceId,
		const Audio::Format& requestedFormat,
		std::function<void(std::span<const char>)> onPcm
	) override;
	void stopCapture() override;
	bool resampleRequired() const override;
	Audio::Format capturedFormat() const override;
	float getPeakValue() const override;

private:
	struct Session;

	boost::asio::io_context& ioContext_;
	const std::function<void()> restart_;
	const std::function<void(const std::string& text)> report_;
	Audio::Format format_;
	std::shared_ptr<Session> session_;
};
