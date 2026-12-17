#pragma once

#include <atomic>
#include <forward_list>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>

#include <boost/asio/io_context.hpp>
#include <boost/asio/streambuf.hpp>

#include "network/NetDefines.h"
#include "portable/AudioCodec.h"
#include "portable/AudioFormat.h"
#include "portable/IAudioCaptureBackend.h"
#include "portable/IResampler.h"

class Server;
class EncoderOpus;
struct ClientInfo;

class CapturePipe {
public:
	/// <summary>
	/// Creates a resampler for the given input and output formats. Injected by the
	/// application so that shared code stays free of platform-specific resamplers.
	/// </summary>
	using ResamplerFactory = std::function<std::unique_ptr<IResampler>(
		const Audio::Format& inputFormat,
		const Audio::Format& outputFormat
	)>;

	CapturePipe(
		const std::wstring& deviceId,
		std::unique_ptr<IAudioCaptureBackend> audioCapture,
		ResamplerFactory resamplerFactory,
		std::shared_ptr<Server> server,
		boost::asio::io_context& io_context,
		bool muted
	);
	~CapturePipe();
	void start();
	float getPeakValue() const;
	void setMuted(bool muted);
	void onClientsUpdate(std::forward_list<ClientInfo> clients);
private:
	// Destroys the active capture
	void stop();
	// Capture callback: processes one captured PCM buffer
	void onPcm(std::span<const char> pcmAudio);
	void process(std::span<const char> pcmAudio, std::shared_ptr<Server> server);
	bool haveClients() const;

	boost::asio::io_context& io_context_;
	const std::wstring device_;
	std::unique_ptr<IAudioCaptureBackend> audioCapture_;
	ResamplerFactory resamplerFactory_;
	std::unique_ptr<IResampler> audioResampler_;
	std::weak_ptr<Server> server_;
	const Audio::Format requestedFormat_;
	boost::asio::streambuf pcmAudioBuffer_;
	std::atomic_bool muted_ = false;
	std::unordered_map<Audio::Compression, std::unique_ptr<EncoderOpus>> encoders_;
	int opusInputSize_;
	static Net::Packet::SequenceNumberType audioSequenceNumber_;
};