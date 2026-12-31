#include "SoxrResampler.h"

#include <soxr.h>

#include <cstdint>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include "portable/AudioError.h"

namespace {
	[[noreturn]] void throwResamplerError(const std::string& message) {
		std::ostringstream ss;
		ss << "soxr resampler error (" << message << ')';
		throw Audio::Error(ss.str());
	}

	soxr_datatype_t toSoxrDataType(const Audio::Format& format) {
		if (Audio::SampleType::Float == format.sampleType && 32 == format.sampleSize) {
			return SOXR_FLOAT32_I;
		}
		if (Audio::SampleType::SignedInt == format.sampleType && 16 == format.sampleSize) {
			return SOXR_INT16_I;
		}
		if (Audio::SampleType::SignedInt == format.sampleType && 32 == format.sampleSize) {
			return SOXR_INT32_I;
		}
		throwResamplerError("unsupported format: " + std::to_string(format.sampleSize)
			+ "-bit samples; only 32-bit float and 16/32-bit signed int are supported");
	}

	template<typename T>
	T readSample(const char* source) {
		T value{};
		std::memcpy(&value, source, sizeof(T));
		return value;
	}

	/// <summary>
	/// Converts <c>frameCount</c> interleaved frames from <c>inputFormat</c>'s channel count to
	/// <c>outputFormat</c>'s, keeping the input sample type. Upmixes map each output channel to
	/// its nearest input channel; downmixes average the input channels that map to each output
	/// channel.
	/// </summary>
	void convertChannels(const char* input, size_t frameCount, char* output,
		const Audio::Format& inputFormat, const Audio::Format& outputFormat) {
		const auto inChannels = static_cast<unsigned>(inputFormat.channelCount);
		const auto outChannels = static_cast<unsigned>(outputFormat.channelCount);
		const auto sampleBytes = inputFormat.sampleSize / 8;
		if (inChannels == outChannels) {
			std::memcpy(output, input, frameCount * inChannels * sampleBytes);
			return;
		}
		const size_t inFrameBytes = inChannels * sampleBytes;
		const size_t outFrameBytes = outChannels * sampleBytes;
		for (size_t frame = 0; frame < frameCount; ++frame) {
			const char* source = input + frame * inFrameBytes;
			char* destination = output + frame * outFrameBytes;
			if (outChannels > inChannels) {
				for (auto channel = 0u; channel < outChannels; ++channel) {
					std::memcpy(destination + channel * sampleBytes,
						source + (channel * inChannels / outChannels) * sampleBytes, sampleBytes);
				}
				continue;
			}
			for (auto channel = 0u; channel < outChannels; ++channel) {
				const auto first = channel * inChannels / outChannels;
				const auto last = (channel + 1) * inChannels / outChannels;
				const auto count = last - first;
				char* target = destination + channel * sampleBytes;
				switch (inputFormat.sampleType) {
				case Audio::SampleType::Float: {
					float sum = 0.0f;
					for (auto channelIndex = first; channelIndex < last; ++channelIndex) {
						sum += readSample<float>(source + channelIndex * sampleBytes);
					}
					const auto average = sum / static_cast<float>(count);
					std::memcpy(target, &average, sizeof(average));
					break;
				}
				case Audio::SampleType::SignedInt:
					if (16 == inputFormat.sampleSize) {
						int sum = 0;
						for (auto channelIndex = first; channelIndex < last; ++channelIndex) {
							sum += readSample<int16_t>(source + channelIndex * sampleBytes);
						}
						const auto average = static_cast<int16_t>(sum / static_cast<int>(count));
						std::memcpy(target, &average, sizeof(average));
					} else {
						int64_t sum = 0;
						for (auto channelIndex = first; channelIndex < last; ++channelIndex) {
							sum += readSample<int32_t>(source + channelIndex * sampleBytes);
						}
						const auto average = static_cast<int32_t>(sum / static_cast<int64_t>(count));
						std::memcpy(target, &average, sizeof(average));
					}
					break;
				default:
					throwResamplerError("unsupported sample type for channel conversion");
				}
			}
		}
	}
}

SoxrResampler::SoxrResampler(const Audio::Format& inputFormat,
	const Audio::Format& outputFormat) {
	configure(inputFormat, outputFormat);
}

SoxrResampler::~SoxrResampler() {
	if (resampler_) {
		soxr_delete(resampler_);
	}
}

void SoxrResampler::configure(const Audio::Format& inputFormat,
	const Audio::Format& outputFormat) {
	if (resampler_) {
		soxr_delete(resampler_);
		resampler_ = nullptr;
	}
	if (inputFormat.sampleRate <= 0 || outputFormat.sampleRate <= 0) {
		throwResamplerError("sample rates must be positive");
	}
	if (inputFormat.channelCount <= 0 || outputFormat.channelCount <= 0) {
		throwResamplerError("channel counts must be positive");
	}
	soxr_io_spec_t ioSpec = soxr_io_spec(toSoxrDataType(inputFormat),
		toSoxrDataType(outputFormat));
	// Dither only matters for final delivery; the signal is re-quantized by the lossy encoder,
	// and keeping the conversion deterministic keeps the output reproducible.
	ioSpec.flags |= SOXR_NO_DITHER;
	const soxr_quality_spec_t qualitySpec = soxr_quality_spec(SOXR_HQ, 0);
	soxr_error_t error = nullptr;
	resampler_ = soxr_create(inputFormat.sampleRate, outputFormat.sampleRate,
		static_cast<unsigned>(outputFormat.channelCount), &error, &ioSpec, &qualitySpec, nullptr);
	if (error || !resampler_) {
		throwResamplerError(std::string("create: ") + soxr_strerror(error));
	}
	inputFormat_ = inputFormat;
	outputFormat_ = outputFormat;
}

void SoxrResampler::process(const std::span<const char>& input, std::vector<char>& output) {
	if (!resampler_ || input.empty()) {
		return;
	}
	const auto inChannels = static_cast<unsigned>(inputFormat_.channelCount);
	const auto outChannels = static_cast<unsigned>(outputFormat_.channelCount);
	const auto inSampleBytes = inputFormat_.sampleSize / 8;
	const auto outSampleBytes = outputFormat_.sampleSize / 8;
	const size_t inFrameBytes = inChannels * inSampleBytes;
	const size_t outFrameBytes = outChannels * outSampleBytes;
	const size_t frameCount = input.size() / inFrameBytes;
	if (0 == frameCount) {
		return;
	}
	converted_.resize(frameCount * outChannels * inSampleBytes);
	convertChannels(input.data(), frameCount, converted_.data(), inputFormat_, outputFormat_);
	// The polyphase filter can emit slightly more than the ideal rate ratio because of filter
	// history; give it headroom and let soxr hold back any remainder internally.
	const size_t outFrameCapacity = static_cast<size_t>(static_cast<double>(frameCount)
		* outputFormat_.sampleRate / inputFormat_.sampleRate) + 512;
	soxrOutput_.resize(outFrameCapacity * outSampleBytes * outChannels);
	size_t inputDone = 0;
	size_t outputDone = 0;
	const soxr_error_t error = soxr_process(resampler_, converted_.data(), frameCount, &inputDone,
		soxrOutput_.data(), outFrameCapacity, &outputDone);
	if (error) {
		throwResamplerError(std::string("process: ") + soxr_strerror(error));
	}
	output.insert(output.end(), soxrOutput_.data(),
		soxrOutput_.data() + outputDone * outFrameBytes);
}