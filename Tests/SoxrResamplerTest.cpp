#include "pch.h"
#include "audio/SoxrResampler.h"
#include "portable/AudioError.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <utility>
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
		// The filter holds a bounded startup latency, so prime it and measure the total over several calls.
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

	// RMS of the left and right channels of the output for a sine played on some of the speakers
	std::pair<double, double> downmixToStereo(int channelCount, uint32_t channelMask,
		const std::vector<int>& activeChannels) {
		constexpr int frameCount = 4800;
		std::vector<float> input(static_cast<size_t>(frameCount) * channelCount, 0.0f);
		for (int frame = 0; frame < frameCount; ++frame) {
			for (const int channel : activeChannels) {
				input[static_cast<size_t>(frame) * channelCount + channel] =
					static_cast<float>(0.5 * std::sin(2.0 * kPi * 440.0 * frame / 48000));
			}
		}
		auto inputFormat = makeFormat(48000, channelCount, 32, SampleType::Float);
		inputFormat.channelMask = channelMask;
		SoxrResampler resampler(inputFormat, makeFormat(48000, 2, 16, SampleType::SignedInt));
		std::vector<char> output;
		resampler.process(std::span<const char>(reinterpret_cast<const char*>(input.data()),
			input.size() * sizeof(float)), output);

		double left = 0.0;
		double right = 0.0;
		const auto* samples = reinterpret_cast<const int16_t*>(output.data());
		const auto outFrames = frameCount16(output, 2);
		for (size_t frame = 0; frame < outFrames; ++frame) {
			left += std::pow(samples[frame * 2] / 32768.0, 2);
			right += std::pow(samples[frame * 2 + 1] / 32768.0, 2);
		}
		return { std::sqrt(left / outFrames), std::sqrt(right / outFrames) };
	}

	constexpr double kSineRms = 0.5 * 0.70710678;
	constexpr double kMinus3dB = 0.70710678;
	constexpr uint32_t kFront = Speaker::frontLeft | Speaker::frontRight;
	constexpr uint32_t kCenterAndLfe = Speaker::frontCenter | Speaker::lowFrequency;
	constexpr uint32_t kSide = Speaker::sideLeft | Speaker::sideRight;
	constexpr uint32_t kBack = Speaker::backLeft | Speaker::backRight;

	// Stereo content on a surround device plays on the front speakers only
	TEST(SoxrResampler, SurroundDownmixKeepsStereoContent) {
		const std::pair<int, uint32_t> layouts[] = {
			{ 4, kFront | kBack }, { 6, kFront | kCenterAndLfe | kBack },
			{ 6, kFront | kCenterAndLfe | kSide }, { 8, kFront | kCenterAndLfe | kBack | kSide },
			// Unknown layouts
			{ 3, 0 }, { 4, 0 }, { 5, 0 }, { 6, 0 }, { 7, 0 }, { 8, 0 }
		};
		for (const auto& [channelCount, mask] : layouts) {
			SCOPED_TRACE(testing::Message() << channelCount << " channels, mask " << mask);
			const auto [left, right] = downmixToStereo(channelCount, mask, { 0, 1 });
			EXPECT_NEAR(left, kSineRms, 0.01);
			EXPECT_NEAR(right, kSineRms, 0.01);
		}
	}

	TEST(SoxrResampler, SurroundDownmixKeepsSides) {
		constexpr auto mask = kFront | kCenterAndLfe | kBack | kSide;
		const auto [frontLeft, frontRight] = downmixToStereo(8, mask, { 1 });
		EXPECT_NEAR(frontLeft, 0.0, 0.001);
		EXPECT_NEAR(frontRight, kSineRms, 0.01);

		const auto [centerLeft, centerRight] = downmixToStereo(8, mask, { 2 });
		EXPECT_NEAR(centerLeft, kSineRms * kMinus3dB, 0.01);
		EXPECT_NEAR(centerRight, kSineRms * kMinus3dB, 0.01);

		const auto [lfeLeft, lfeRight] = downmixToStereo(8, mask, { 3 });
		EXPECT_NEAR(lfeLeft, 0.0, 0.001);
		EXPECT_NEAR(lfeRight, 0.0, 0.001);

		for (const int leftSurround : { 4, 6 }) {
			const auto [left, right] = downmixToStereo(8, mask, { leftSurround });
			EXPECT_NEAR(left, kSineRms * kMinus3dB, 0.01);
			EXPECT_NEAR(right, 0.0, 0.001);
		}
	}

	// All channels at full scale add up to more than full scale, which must clip, not wrap around
	TEST(SoxrResampler, SurroundDownmixClips) {
		auto inputFormat = makeFormat(48000, 6, 16, SampleType::SignedInt);
		std::vector<int16_t> input(480 * 6, 30000);
		SoxrResampler fromInt(inputFormat, makeFormat(48000, 2, 16, SampleType::SignedInt));
		std::vector<char> output;
		fromInt.process(std::span<const char>(reinterpret_cast<const char*>(input.data()),
			input.size() * sizeof(int16_t)), output);

		const auto floatInput = makeConstantFloat(48000, 6, 480, 0.9f);
		SoxrResampler fromFloat(makeFormat(48000, 6, 32, SampleType::Float),
			makeFormat(48000, 2, 16, SampleType::SignedInt));
		fromFloat.process(std::span<const char>(floatInput), output);

		const auto* samples = reinterpret_cast<const int16_t*>(output.data());
		ASSERT_GT(frameCount16(output, 2), 900u);
		for (size_t sample = 0; sample < output.size() / sizeof(int16_t); ++sample) {
			ASSERT_GE(samples[sample], 32766);
		}
	}

	// For live streaming the output must keep up with the input
	TEST(SoxrResampler, ConvertsRateWithLowLatency) {
		for (const int rate : { 44100, 88200, 96000, 192000 }) {
			SCOPED_TRACE(rate);
			SoxrResampler resampler(makeFormat(rate, 2, 32, SampleType::Float),
				makeFormat(48000, 2, 16, SampleType::SignedInt));
			const auto input = makeSineFloat(rate, 2, rate / 100, 440.0);
			size_t outFrames = 0;
			for (int tick = 1; tick <= 1000; ++tick) {
				std::vector<char> output;
				resampler.process(std::span<const char>(input), output);
				outFrames += frameCount16(output, 2);
				if (tick < 10) { continue; }
				const double heldMs = tick * 10.0 - outFrames / 48.0;
				ASSERT_LT(heldMs, 8.0) << "tick " << tick;
				ASSERT_GE(heldMs, 0.0) << "tick " << tick;
			}
		}
	}
}
