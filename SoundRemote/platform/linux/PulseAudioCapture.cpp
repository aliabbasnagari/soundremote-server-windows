#include "PulseAudioCapture.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

#include <boost/asio/post.hpp>

#include "common/Util.h"
#include "platform/linux/PulseContext.h"
#include "portable/AudioError.h"

namespace {
	// How often the server delivers audio. Matches the Opus frame length.
	constexpr pa_usec_t fragmentDuration = 10 * PA_USEC_PER_MSEC;

	pa_sample_format_t toPulseFormat(const Audio::Format& format) {
		if (Audio::SampleType::SignedInt == format.sampleType && 16 == format.sampleSize) {
			return PA_SAMPLE_S16LE;
		}
		if (Audio::SampleType::SignedInt == format.sampleType && 32 == format.sampleSize) {
			return PA_SAMPLE_S32LE;
		}
		if (Audio::SampleType::Float == format.sampleType && 32 == format.sampleSize) {
			return PA_SAMPLE_FLOAT32LE;
		}
		throw Audio::Error("Unsupported audio capture format.");
	}

	template<typename T>
	float peakOf(const std::vector<char>& pcm, float fullScale) {
		float peak = 0.0f;
		for (size_t offset = 0; offset + sizeof(T) <= pcm.size(); offset += sizeof(T)) {
			T sample;
			std::memcpy(&sample, pcm.data() + offset, sizeof(T));
			peak = std::max(peak, std::abs(static_cast<float>(sample)) / fullScale);
		}
		return std::min(peak, 1.0f);
	}
}

PulseAudioCapture::PulseAudioCapture(std::shared_ptr<PulseContext> pulse,
	boost::asio::io_context& ioContext) : pulse_(std::move(pulse)), ioContext_(ioContext) {
}

PulseAudioCapture::~PulseAudioCapture() {
	stopCapture();
}

bool PulseAudioCapture::startCapture(
	const std::wstring& deviceId,
	const Audio::Format& requestedFormat,
	std::function<void(std::span<const char>)> onPcm
) {
	stopCapture();
	format_ = requestedFormat;
	const pa_sample_spec sampleSpec{
		toPulseFormat(requestedFormat),
		static_cast<uint32_t>(requestedFormat.sampleRate),
		static_cast<uint8_t>(requestedFormat.channelCount)
	};
	const auto device = Util::toUtf8(deviceId);
	std::string error;
	{
		const PulseContext::Lock lock(*pulse_);
		stream_ = pa_stream_new(pulse_->get(), "Audio capture", &sampleSpec, nullptr);
		if (!stream_) {
			throw Audio::Error("Couldn't create an audio stream: " + pulse_->lastError() + ".");
		}
		pa_stream_set_state_callback(stream_, [](pa_stream*, void* userData) {
			static_cast<PulseAudioCapture*>(userData)->onStreamState();
		}, this);
		pa_stream_set_read_callback(stream_, [](pa_stream*, size_t, void* userData) {
			static_cast<PulseAudioCapture*>(userData)->onStreamReadable();
		}, this);

		pa_buffer_attr bufferAttributes{};
		bufferAttributes.maxlength = static_cast<uint32_t>(-1);
		bufferAttributes.fragsize = static_cast<uint32_t>(
			pa_usec_to_bytes(fragmentDuration, &sampleSpec));
		// The device is selected by the app, so don't let the server move the stream to another one
		const auto flags = static_cast<pa_stream_flags_t>(
			PA_STREAM_ADJUST_LATENCY | PA_STREAM_DONT_MOVE);
		session_ = std::make_shared<Session>(Session{ std::move(onPcm) });
		if (pa_stream_connect_record(stream_, device.c_str(), &bufferAttributes, flags) < 0) {
			error = pulse_->lastError();
		} else {
			auto state = pa_stream_get_state(stream_);
			while (PA_STREAM_IS_GOOD(state) && state != PA_STREAM_READY) {
				pulse_->wait();
				state = pa_stream_get_state(stream_);
			}
			if (state != PA_STREAM_READY) {
				error = pulse_->lastError();
			}
		}
	}
	if (!error.empty()) {
		stopCapture();
		throw Audio::Error("Couldn't capture audio from \"" + device + "\": " + error + ".");
	}
	return true;
}

void PulseAudioCapture::stopCapture() {
	if (stream_) {
		const PulseContext::Lock lock(*pulse_);
		pa_stream_set_state_callback(stream_, nullptr, nullptr);
		pa_stream_set_read_callback(stream_, nullptr, nullptr);
		pa_stream_disconnect(stream_);
		pa_stream_unref(stream_);
		stream_ = nullptr;
	}
	session_.reset();
	peak_ = -1.0f;
}

bool PulseAudioCapture::resampleRequired() const {
	return false;
}

Audio::Format PulseAudioCapture::capturedFormat() const {
	return format_;
}

float PulseAudioCapture::getPeakValue() const {
	return peak_;
}

void PulseAudioCapture::onStreamState() {
	pulse_->signal();
	if (pa_stream_get_state(stream_) != PA_STREAM_FAILED) { return; }
	// If it failed to start, startCapture has already reset the session when this handler runs
	boost::asio::post(ioContext_, [session = std::weak_ptr<Session>(session_)]() {
		if (!session.expired()) {
			throw Audio::Error("Audio capture stopped: the device is no longer available.");
		}
	});
}

void PulseAudioCapture::onStreamReadable() {
	while (pa_stream_readable_size(stream_) > 0) {
		const void* data = nullptr;
		size_t size = 0;
		if (pa_stream_peek(stream_, &data, &size) < 0 || size == 0) { return; }
		// Null data is a gap in the recording, it is replaced with silence
		std::vector<char> pcm(size);
		if (data) {
			std::memcpy(pcm.data(), data, size);
		}
		pa_stream_drop(stream_);
		updatePeak(pcm);
		deliver(std::move(pcm));
	}
}

void PulseAudioCapture::deliver(std::vector<char> pcm) {
	boost::asio::post(ioContext_,
		[weak = std::weak_ptr<Session>(session_), pcm = std::move(pcm)]() {
			if (const auto session = weak.lock()) {
				session->onPcm({ pcm.data(), pcm.size() });
			}
		});
}

void PulseAudioCapture::updatePeak(const std::vector<char>& pcm) {
	if (Audio::SampleType::Float == format_.sampleType) {
		peak_ = peakOf<float>(pcm, 1.0f);
	} else if (16 == format_.sampleSize) {
		peak_ = peakOf<int16_t>(pcm, 32768.0f);
	} else {
		peak_ = peakOf<int32_t>(pcm, 2147483648.0f);
	}
}
