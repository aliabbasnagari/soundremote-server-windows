#pragma once

#include <atlbase.h>
#include <mmreg.h>

#include <chrono>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/asio/steady_timer.hpp>

#include "audio/AudioUtil.h"
#include "portable/IAudioCaptureBackend.h"

struct IAudioClient;
struct IAudioCaptureClient;
struct IAudioMeterInformation;

class AudioCapture : public IAudioCaptureBackend {
public:
	/// <summary>
	/// Creates AudioCapture.
	/// </summary>
	/// <param name="ioContext"><c>boost::asio::io_context</c> to use by the capture timer.</param>
	explicit AudioCapture(boost::asio::io_context& ioContext);
	~AudioCapture() override;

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
	using WaveFormat = std::unique_ptr<WAVEFORMATEXTENSIBLE,
		Audio::CoDeleter<WAVEFORMATEXTENSIBLE>>;
	// Hundreds nanoseconds
	using BufferDuration = std::chrono::duration<long, std::ratio_multiply<std::hecto, std::nano>>;

	/// <summary>
	/// Delivers all currently available capture buffers through <c>onPcm_</c>. Generates
	/// silence when the device provides no data for longer than the buffer duration.
	/// </summary>
	void drainPackets();
	/// <summary>
	/// Arms the capture timer for the next period.
	/// </summary>
	void scheduleTimer();
	void onTimer(const boost::system::error_code& ec);

	boost::asio::io_context& ioContext_;
	boost::asio::steady_timer timer_;
	std::function<void(std::span<const char>)> onPcm_;
	bool capturing_ = false;
	bool resampleRequired_ = false;
	Audio::Format capturedFormat_{};
	BufferDuration bufferDuration_ = BufferDuration::zero();
	BufferDuration timerPeriod_ = BufferDuration::zero();
	BufferDuration uncompensatedSilenceDuration_ = BufferDuration::zero();
	std::vector<unsigned char> silenceBuffer_;
	size_t silenceBufferSize_ = 0;
	std::unique_ptr<Audio::CoUninitializer> coUninitializer_;
	WaveFormat supportedWaveFormat_;
	CComPtr<IAudioClient> audioClient_;
	CComPtr<IAudioCaptureClient> captureClient_;
	CComPtr<IAudioMeterInformation> meterInfo_;
};