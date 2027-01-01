#include "SoxrResampler.h"

#include <soxr.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

#include "portable/AudioError.h"

namespace {
	namespace Speaker = Audio::Speaker;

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

	/// <summary>
	/// Usual speaker layout for a channel count, for devices that don't report one.
	/// </summary>
	uint32_t defaultChannelMask(int channelCount) {
		constexpr uint32_t front = Speaker::frontLeft | Speaker::frontRight;
		constexpr uint32_t back = Speaker::backLeft | Speaker::backRight;
		constexpr uint32_t side = Speaker::sideLeft | Speaker::sideRight;
		constexpr uint32_t centerAndLfe = Speaker::frontCenter | Speaker::lowFrequency;
		switch (channelCount) {
		case 3: return front | Speaker::frontCenter;
		case 4: return front | back;
		case 5: return front | Speaker::frontCenter | back;
		case 6: return front | centerAndLfe | back;
		case 7: return front | centerAndLfe | back | Speaker::backCenter;
		case 8: return front | centerAndLfe | back | side;
		default: return front;
		}
	}

	struct StereoGain {
		double left;
		double right;
	};

	/// <summary>
	/// How much a speaker contributes to each side of a stereo downmix. Coefficients follow
	/// ITU-R BS.775: fronts at unity so stereo content keeps its level, center and surrounds at
	/// -3 dB, LFE dropped.
	/// </summary>
	StereoGain stereoGain(uint32_t speaker) {
		constexpr double minus3dB = 0.70710678118654752;
		switch (speaker) {
		case Speaker::frontLeft:
			return { 1.0, 0.0 };
		case Speaker::frontRight:
			return { 0.0, 1.0 };
		case Speaker::frontCenter:
			return { minus3dB, minus3dB };
		case Speaker::backLeft: case Speaker::sideLeft: case Speaker::frontLeftOfCenter:
		case Speaker::topFrontLeft: case Speaker::topBackLeft:
			return { minus3dB, 0.0 };
		case Speaker::backRight: case Speaker::sideRight: case Speaker::frontRightOfCenter:
		case Speaker::topFrontRight: case Speaker::topBackRight:
			return { 0.0, minus3dB };
		case Speaker::backCenter: case Speaker::topCenter: case Speaker::topFrontCenter:
		case Speaker::topBackCenter:
			return { 0.5, 0.5 };
		default:	// LFE and unknown positions
			return { 0.0, 0.0 };
		}
	}

	std::vector<double> stereoDownmixMatrix(const Audio::Format& inputFormat) {
		const auto channelCount = inputFormat.channelCount;
		const auto mask = inputFormat.channelMask != 0
			? inputFormat.channelMask : defaultChannelMask(channelCount);
		std::vector<double> matrix(2 * static_cast<size_t>(channelCount), 0.0);
		int channel = 0;
		for (int bit = 0; bit < 32 && channel < channelCount; ++bit) {
			const uint32_t speaker = uint32_t{ 1 } << bit;
			if ((mask & speaker) == 0) { continue; }
			const auto gain = stereoGain(speaker);
			matrix[channel] = gain.left;
			matrix[channelCount + channel] = gain.right;
			++channel;
		}
		return matrix;
	}

	/// <summary>
	/// Upmixes map each output channel to its nearest input channel, downmixes average the input
	/// channels that map to each output channel.
	/// </summary>
	std::vector<double> positionalMixMatrix(int inChannels, int outChannels) {
		std::vector<double> matrix(static_cast<size_t>(inChannels) * outChannels, 0.0);
		for (int out = 0; out < outChannels; ++out) {
			const int first = out * inChannels / outChannels;
			const int last = std::max(first + 1, (out + 1) * inChannels / outChannels);
			for (int in = first; in < last; ++in) {
				matrix[static_cast<size_t>(out) * inChannels + in] = 1.0 / (last - first);
			}
		}
		return matrix;
	}

	std::vector<double> createMixMatrix(const Audio::Format& inputFormat,
		const Audio::Format& outputFormat) {
		if (inputFormat.channelCount == outputFormat.channelCount) { return {}; }
		if (outputFormat.channelCount == 2 && inputFormat.channelCount > 2) {
			return stereoDownmixMatrix(inputFormat);
		}
		return positionalMixMatrix(inputFormat.channelCount, outputFormat.channelCount);
	}

	template<typename T>
	void mixChannels(const char* input, size_t frameCount, const std::vector<double>& matrix,
		size_t inChannels, size_t outChannels, char* output) {
		for (size_t frame = 0; frame < frameCount; ++frame) {
			for (size_t out = 0; out < outChannels; ++out) {
				double sum = 0.0;
				for (size_t in = 0; in < inChannels; ++in) {
					T sample;
					std::memcpy(&sample, input + (frame * inChannels + in) * sizeof(T), sizeof(T));
					sum += matrix[out * inChannels + in] * sample;
				}
				// Float samples may exceed full scale here, soxr clips them on the conversion to int.
				if constexpr (std::is_integral_v<T>) {
					sum = std::clamp(std::round(sum),
						static_cast<double>(std::numeric_limits<T>::min()),
						static_cast<double>(std::numeric_limits<T>::max()));
				}
				const T result = static_cast<T>(sum);
				std::memcpy(output + (frame * outChannels + out) * sizeof(T), &result, sizeof(T));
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
	// The constant-rate engine filters in FFT blocks: it holds back about 20 ms of audio and
	// releases it in bursts, which is too much for live streaming. The variable-rate engine has
	// the same passband without the blocks, so use it at a fixed ratio.
	const bool convertRate = inputFormat.sampleRate != outputFormat.sampleRate;
	const soxr_quality_spec_t qualitySpec = soxr_quality_spec(SOXR_HQ, convertRate ? SOXR_VR : 0);
	soxr_error_t error = nullptr;
	resampler_ = soxr_create(inputFormat.sampleRate, outputFormat.sampleRate,
		static_cast<unsigned>(outputFormat.channelCount), &error, &ioSpec, &qualitySpec, nullptr);
	if (error || !resampler_) {
		throwResamplerError(std::string("create: ") + soxr_strerror(error));
	}
	if (convertRate) {
		error = soxr_set_io_ratio(resampler_,
			static_cast<double>(inputFormat.sampleRate) / outputFormat.sampleRate, 0);
		if (error) {
			throwResamplerError(std::string("set ratio: ") + soxr_strerror(error));
		}
	}
	inputFormat_ = inputFormat;
	outputFormat_ = outputFormat;
	mixMatrix_ = createMixMatrix(inputFormat, outputFormat);
}

void SoxrResampler::process(const std::span<const char>& input, std::vector<char>& output) {
	if (!resampler_ || input.empty()) {
		return;
	}
	const auto inChannels = static_cast<size_t>(inputFormat_.channelCount);
	const auto outChannels = static_cast<size_t>(outputFormat_.channelCount);
	const size_t inSampleBytes = inputFormat_.sampleSize / 8;
	const size_t outFrameBytes = outChannels * (outputFormat_.sampleSize / 8);
	const size_t frameCount = input.size() / (inChannels * inSampleBytes);
	if (0 == frameCount) {
		return;
	}

	const char* source = input.data();
	if (!mixMatrix_.empty()) {
		mixed_.resize(frameCount * outChannels * inSampleBytes);
		if (Audio::SampleType::Float == inputFormat_.sampleType) {
			mixChannels<float>(source, frameCount, mixMatrix_, inChannels, outChannels, mixed_.data());
		} else if (16 == inputFormat_.sampleSize) {
			mixChannels<int16_t>(source, frameCount, mixMatrix_, inChannels, outChannels, mixed_.data());
		} else {
			mixChannels<int32_t>(source, frameCount, mixMatrix_, inChannels, outChannels, mixed_.data());
		}
		source = mixed_.data();
	}

	// The filter can emit slightly more than the ideal rate ratio because of its history.
	const size_t outFrameCapacity = static_cast<size_t>(static_cast<double>(frameCount)
		* outputFormat_.sampleRate / inputFormat_.sampleRate) + 512;
	soxrOutput_.resize(outFrameCapacity * outFrameBytes);
	size_t consumed = 0;
	size_t inputDone = 0;
	size_t outputDone = 0;
	do {
		const soxr_error_t error = soxr_process(resampler_,
			source + consumed * outChannels * inSampleBytes, frameCount - consumed, &inputDone,
			soxrOutput_.data(), outFrameCapacity, &outputDone);
		if (error) {
			throwResamplerError(std::string("process: ") + soxr_strerror(error));
		}
		output.insert(output.end(), soxrOutput_.data(),
			soxrOutput_.data() + outputDone * outFrameBytes);
		consumed += inputDone;
	} while (outputDone == outFrameCapacity || (consumed < frameCount && inputDone > 0));
}
