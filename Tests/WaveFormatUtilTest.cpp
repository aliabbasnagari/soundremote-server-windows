#include "pch.h"
#include "platform/win/WaveFormatUtil.h"

namespace {
	TEST(WaveFormatUtil, KeepsTheChannelLayout) {
		Audio::Format format;
		format.sampleRate = 96000;
		format.channelCount = 6;
		format.sampleSize = 32;
		format.sampleType = Audio::SampleType::Float;
		format.channelMask = KSAUDIO_SPEAKER_5POINT1_SURROUND;

		auto* waveFormat = createWaveFormat(format);
		ASSERT_NE(waveFormat, nullptr);
		const auto actual = toAudioFormat(*waveFormat);
		CoTaskMemFree(waveFormat);

		EXPECT_EQ(actual.sampleRate, 96000);
		EXPECT_EQ(actual.channelCount, 6);
		EXPECT_EQ(actual.sampleSize, 32);
		EXPECT_EQ(actual.sampleType, Audio::SampleType::Float);
		EXPECT_EQ(actual.channelMask, static_cast<uint32_t>(KSAUDIO_SPEAKER_5POINT1_SURROUND));
	}

	TEST(WaveFormatUtil, ReadsNonExtensibleFormats) {
		WAVEFORMATEXTENSIBLE waveFormat{};
		waveFormat.Format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
		waveFormat.Format.nChannels = 2;
		waveFormat.Format.nSamplesPerSec = 44100;
		waveFormat.Format.wBitsPerSample = 32;
		// Not a part of the format when the tag isn't extensible
		waveFormat.dwChannelMask = 0xFFFF;

		const auto actual = toAudioFormat(waveFormat);

		EXPECT_EQ(actual.sampleType, Audio::SampleType::Float);
		EXPECT_EQ(actual.channelMask, 0u);
	}
}
