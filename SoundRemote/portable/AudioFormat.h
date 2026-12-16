#pragma once

#include "common/Util.h"

namespace Audio {
	enum class SampleType {
		Unknown = 0,
		SignedInt = 1,
		UnSignedInt = 2,
		Float = 3
	};

	struct Format {
		int sampleRate = 48000;
		int channelCount = 2;
		int sampleSize = 16;
		SampleType sampleType = SampleType::SignedInt;
		Util::Endian byteOrder = Util::Endian::Little;
	};
}