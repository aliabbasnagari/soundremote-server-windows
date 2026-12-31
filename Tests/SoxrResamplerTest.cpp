#include "pch.h"
#include "audio/SoxrResampler.h"
#include "portable/AudioError.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace {
	using namespace Audio;

	constexpr double kPi = 3.14159265358979323846;

	Format makeFormat(int sampleRate, int channelCount, int sampleSize, SampleType sampleType) {
		Format format;
		format.sampleRate = sampleRate;
		format.channelCount = channelCount;
		format.sampleSize = sampleSize;
		format.sampleType = sampleType;
		return format;
	}

	std::vector<char> makeSine16(int sampleRate, int channelCount, int frameCount, double frequency,
		double amplitude = 0.5) {
		std::vector<char> pcm(static_cast<size_t>(frameCount) * channelCount * sizeof(int16_t));
		auto* samples = reinterpret_cast<int16_t*>(pcm.data());
		for (int frame = 0; frame < frameCount; ++frame) {
			const auto value = static_cast<int16_t>(amplitude * 32767.0
				* std::sin(2.0 * kPi * frequency * frame / sampleRate));
			for (int channel = 0; channel < channelCount; ++channel) {
				*samples++ = value;
			}
		}
		return pcm;
	}

	std::vector<char> makeSineFloat(int sampleRate, int channelCount, int frameCount, double frequency,
		float amplitude = 0.5f) {
		std::vector<char> pcm(static_cast<size_t>(frameCount) * channelCount * sizeof(float));
		auto* samples = reinterpret_cast<float*>(pcm.data());
		for (int frame = 0; frame < frameCount; ++frame) {
			const auto value = static_cast<float>(amplitude
				* std::sin(2.0 * kPi * frequency * frame / sampleRate));
			for (int channel = 0; channel < channelCount; ++channel) {
				*samples++ = value;
			}
		}
		return pcm;
	}

	std::vector<char> makeConstantFloat(int sampleRate, int channelCount, int frameCount,
		float value) {
		std::vector<char> pcm(static_cast<size_t>(frameCount) * channelCount * sizeof(float));
		auto* samples = reinterpret_cast<float*>(pcm.data());
		for (size_t sample = 0; sample < pcm.size() / sizeof(float); ++sample) {
			*samples++ = value;
		}
		return pcm;
	}

	double rms16(const std::vector<char>& pcm) {
		double sum = 0.0;
		const auto* samples = reinterpret_cast<const int16_t*>(pcm.data());
		const auto count = pcm.size() / sizeof(int16_t);
		for (size_t sample = 0; sample < count; ++sample) {
			const auto normalized = samples[sample] / 32768.0;
			sum += normalized * normalized;
		}
		return std::sqrt(sum / count);
	}

	double rmsFloat(const std::vector<char>& pcm) {
		double sum = 0.0;
		const auto* samples = reinterpret_cast<const float*>(pcm.data());
		const auto count = pcm.size() / sizeof(float);
		for (size_t sample = 0; sample < count; ++sample) {
			sum += static_cast<double>(samples[sample]) * samples[sample];
		}
		return std::sqrt(sum / count);
	}

	size_t frameCount16(const std::vector<char>& pcm, int channelCount) {
		return pcm.size() / (channelCount * sizeof(int16_t));
	}

	TEST(SoxrResampler, SameRatePreservesSignal) {
		const auto input = makeSine16(48000, 2, 4800, 440.0);
		SoxrResampler resampler(makeFormat(48000, 2, 16, SampleType::SignedInt),
			makeFormat(48000, 2, 16, SampleType::SignedInt));

		std::vector<char> output;
		resampler.process(std::span<const char>(input), output);

		const auto inFrames = frameCount16(input, 2);
		const auto outFrames = frameCount16(output, 2);
		ASSERT_GT(outFrames, 0u);
		const auto expected = static_cast<double>(inFrames);
		EXPECT_NEAR(static_cast<double>(outFrames), expected, expected * 0.05);
		EXPECT_NEAR(rms16(output), rms16(input), rms16(input) * 0.1);
	}

	TEST(SoxrResampler, Upsamples44To48) {
		// soxr consumes all input but emits it in bursts and holds a bounded startup latency,
		// so prime the filter and measure the total over several calls.
		const auto input = makeSineFloat(44100, 2, 4800, 440.0);
		const auto inputSpan = std::span<const char>(input);
		SoxrResampler resampler(makeFormat(44100, 2, 32, SampleType::Float),
			makeFormat(48000, 2, 16, SampleType::SignedInt));

		std::vector<char> discarded;
		resampler.process(inputSpan, discarded);
		resampler.process(inputSpan, discarded);

		std::vector<char> output;
		for (int call = 0; call < 8; ++call) {
			resampler.process(inputSpan, output);
		}

		const auto outFrames = frameCount16(output, 2);
		const auto expected = 8.0 * 4800.0 * 48000.0 / 44100.0;
		ASSERT_GT(outFrames, 0u);
		EXPECT_NEAR(static_cast<double>(outFrames), expected, expected * 0.08);
		EXPECT_NEAR(rms16(output), rmsFloat(input), rmsFloat(input) * 0.15);
	}

	TEST(SoxrResampler, Downsamples48To16) {
		const auto input = makeSine16(48000, 2, 4800, 440.0);
		const auto inputSpan = std::span<const char>(input);
		SoxrResampler resampler(makeFormat(48000, 2, 16, SampleType::SignedInt),
			makeFormat(16000, 2, 16, SampleType::SignedInt));

		std::vector<char> discarded;
		resampler.process(inputSpan, discarded);
		resampler.process(inputSpan, discarded);

		std::vector<char> output;
		for (int call = 0; call < 8; ++call) {
			resampler.process(inputSpan, output);
		}

		const auto outFrames = frameCount16(output, 2);
		const auto expected = 8.0 * 1600.0;
		EXPECT_NEAR(static_cast<double>(outFrames), expected, expected * 0.06);
	}

	TEST(SoxrResampler, UpmixesMonoToStereo) {
		const auto input = makeSine16(48000, 1, 4800, 440.0);
		SoxrResampler resampler(makeFormat(48000, 1, 16, SampleType::SignedInt),
			makeFormat(48000, 2, 16, SampleType::SignedInt));

		std::vector<char> output;
		resampler.process(std::span<const char>(input), output);

		const auto outFrames = frameCount16(output, 2);
		ASSERT_GT(outFrames, 0u);
		EXPECT_NEAR(static_cast<double>(outFrames), 4800.0, 4800.0 * 0.05);
		const auto* samples = reinterpret_cast<const int16_t*>(output.data());
		for (size_t frame = 0; frame < outFrames; ++frame) {
			ASSERT_EQ(samples[frame * 2], samples[frame * 2 + 1]);
		}
	}

	TEST(SoxrResampler, DownmixesStereoToMono) {
		auto input = makeSine16(48000, 2, 4800, 440.0);
		SoxrResampler resampler(makeFormat(48000, 2, 16, SampleType::SignedInt),
			makeFormat(48000, 1, 16, SampleType::SignedInt));

		std::vector<char> output;
		resampler.process(std::span<const char>(input), output);

		const auto outFrames = frameCount16(output, 1);
		ASSERT_GT(outFrames, 0u);
		EXPECT_NEAR(rms16(output), rms16(input), rms16(input) * 0.1);
	}

	TEST(SoxrResampler, ConvertsFloatToSignedInt16) {
		const auto input = makeConstantFloat(48000, 2, 480, 0.5f);
		SoxrResampler resampler(makeFormat(48000, 2, 32, SampleType::Float),
			makeFormat(48000, 2, 16, SampleType::SignedInt));

		std::vector<char> output;
		resampler.process(std::span<const char>(input), output);

		const auto outFrames = frameCount16(output, 2);
		ASSERT_GT(outFrames, 100u);
		const auto* samples = reinterpret_cast<const int16_t*>(output.data());
		// Skip the first 100 frames so the filter transient cannot affect the check.
		for (size_t frame = 100; frame < outFrames; ++frame) {
			for (int channel = 0; channel < 2; ++channel) {
				const auto sample = samples[frame * 2 + channel];
				ASSERT_GE(sample, 16375);
				ASSERT_LE(sample, 16393);
			}
		}
	}

	TEST(SoxrResampler, EmptyAndPartialInputProduceNoOutput) {
		SoxrResampler resampler(makeFormat(48000, 2, 16, SampleType::SignedInt),
			makeFormat(48000, 2, 16, SampleType::SignedInt));

		std::vector<char> output;
		const char partial[3] = { 1, 2, 3 };
		resampler.process({}, output);
		resampler.process(std::span<const char>(partial), output);
		EXPECT_TRUE(output.empty());

		const auto input = makeSine16(48000, 2, 480, 440.0);
		resampler.process(std::span<const char>(input), output);
		EXPECT_FALSE(output.empty());
	}

	TEST(SoxrResampler, ThrowsOnUnsupportedFormat) {
		const auto stereoInt16 = makeFormat(48000, 2, 16, SampleType::SignedInt);
		EXPECT_THROW(SoxrResampler(makeFormat(48000, 2, 16, SampleType::UnSignedInt),
			stereoInt16), Audio::Error);
		EXPECT_THROW(SoxrResampler(makeFormat(48000, 2, 24, SampleType::SignedInt),
			stereoInt16), Audio::Error);
		EXPECT_THROW(SoxrResampler(stereoInt16,
			makeFormat(48000, 2, 16, SampleType::UnSignedInt)), Audio::Error);
	}

	TEST(SoxrResampler, ReconfiguresAndProcesses) {
		SoxrResampler resampler(makeFormat(44100, 2, 32, SampleType::Float),
			makeFormat(48000, 2, 16, SampleType::SignedInt));
		resampler.configure(makeFormat(48000, 2, 16, SampleType::SignedInt),
			makeFormat(16000, 2, 16, SampleType::SignedInt));

		const auto input = makeSine16(48000, 2, 480, 440.0);
		const auto inputSpan = std::span<const char>(input);
		std::vector<char> output;
		for (int call = 0; call < 10; ++call) {
			resampler.process(inputSpan, output);
		}
		const auto outFrames = frameCount16(output, 2);
		// 4800 input frames ideal 1600 output frames, less soxr's bounded startup hold.
		EXPECT_GT(outFrames, 1200u);
		EXPECT_LT(outFrames, 2000u);
	}
}