#pragma once

#include <cstdint>

#include "common/Util.h"

namespace Audio {
	enum class SampleType {
		Unknown = 0,
		SignedInt = 1,
		UnSignedInt = 2,
		Float = 3
	};

	/// <summary>
	/// Speaker positions for <c>Format::channelMask</c>. Channels are interleaved in ascending
	/// bit order. Values match the WAVEFORMATEXTENSIBLE <c>SPEAKER_*</c> constants.
	/// </summary>
	namespace Speaker {
		constexpr uint32_t frontLeft = 0x1;
		constexpr uint32_t frontRight = 0x2;
		constexpr uint32_t frontCenter = 0x4;
		constexpr uint32_t lowFrequency = 0x8;
		constexpr uint32_t backLeft = 0x10;
		constexpr uint32_t backRight = 0x20;
		constexpr uint32_t frontLeftOfCenter = 0x40;
		constexpr uint32_t frontRightOfCenter = 0x80;
		constexpr uint32_t backCenter = 0x100;
		constexpr uint32_t sideLeft = 0x200;
		constexpr uint32_t sideRight = 0x400;
		constexpr uint32_t topCenter = 0x800;
		constexpr uint32_t topFrontLeft = 0x1000;
		constexpr uint32_t topFrontCenter = 0x2000;
		constexpr uint32_t topFrontRight = 0x4000;
		constexpr uint32_t topBackLeft = 0x8000;
		constexpr uint32_t topBackCenter = 0x10000;
		constexpr uint32_t topBackRight = 0x20000;
	}

	struct Format {
		int sampleRate = 48000;
		int channelCount = 2;
		int sampleSize = 16;
		SampleType sampleType = SampleType::SignedInt;
		Util::Endian byteOrder = Util::Endian::Little;
		/// Bit field of <c>Speaker</c> values, 0 if the channel layout is not known.
		uint32_t channelMask = 0;
	};
}
