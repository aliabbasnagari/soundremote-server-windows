#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <boost/asio/io_context.hpp>

#include "portable/AudioFormat.h"
#include "portable/IAudioCaptureBackend.h"

class PulseContext;
struct pa_stream;

/// <summary>
/// Captures audio from a PulseAudio or PipeWire source. The server converts it to the requested
/// format, so resampling is never required.
/// </summary>
class PulseAudioCapture final : public IAudioCaptureBackend {
public:
	PulseAudioCapture(std::shared_ptr<PulseContext> pulse, boost::asio::io_context& ioContext);
	~PulseAudioCapture() override;

	PulseAudioCapture(const PulseAudioCapture&) = delete;
	PulseAudioCapture& operator=(const PulseAudioCapture&) = delete;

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
	struct Session {
		std::function<void(std::span<const char>)> onPcm;
	};

	// Called on the PulseAudio thread
	void onStreamState();
	void onStreamReadable();
	void deliver(std::vector<char> pcm);
	void updatePeak(const std::vector<char>& pcm);

	std::shared_ptr<PulseContext> pulse_;
	boost::asio::io_context& ioContext_;
	pa_stream* stream_ = nullptr;
	// Posted handlers hold weak references, resetting it makes them do nothing
	std::shared_ptr<Session> session_;
	Audio::Format format_;
	std::atomic<float> peak_ = -1.0f;
};
