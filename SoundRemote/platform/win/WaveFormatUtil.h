#pragma once

#include <objbase.h>
#include <ks.h>
#include <ksmedia.h>
#include <mmreg.h>

#include "portable/AudioFormat.h"

/// <summary>
/// Allocates and returns a pointer to a WaveFormat initiated from the passed
/// <code>Audio::Format</code>. Caller owns the memory (<c>CoTaskMemFree</c>).
/// </summary>
/// <param name="format">Audio format to initiate from.</param>
/// <returns>Pointer to the created WaveFormat or NULL on allocation failure.</returns>
inline WAVEFORMATEXTENSIBLE* createWaveFormat(const Audio::Format& format) {
	auto result =
		reinterpret_cast<WAVEFORMATEXTENSIBLE*>(CoTaskMemAlloc(sizeof(WAVEFORMATEXTENSIBLE)));
	if (NULL == result) {
		return NULL;
	}
	result->Format.nChannels = format.channelCount;
	result->Format.nSamplesPerSec = format.sampleRate;
	result->Format.wBitsPerSample = format.sampleSize;
	result->Format.cbSize = 22;
	result->Format.nBlockAlign = result->Format.nChannels * result->Format.wBitsPerSample / 8;
	result->Format.nAvgBytesPerSec = result->Format.nSamplesPerSec * result->Format.nBlockAlign;
	result->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
	result->Samples.wValidBitsPerSample = result->Format.wBitsPerSample;
	if (format.channelMask != 0) {
		// Audio::Speaker values are the same as SPEAKER_*
		result->dwChannelMask = format.channelMask;
	} else {
		switch (format.channelCount) {
		case 1:
			result->dwChannelMask = KSAUDIO_SPEAKER_MONO;
			break;
		case 2:
			result->dwChannelMask = KSAUDIO_SPEAKER_STEREO;
			break;
		default:
			result->dwChannelMask = 0;
		}
	}
	switch (format.sampleType) {
	case Audio::SampleType::SignedInt:
	case Audio::SampleType::UnSignedInt:
		result->SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
		break;
	case Audio::SampleType::Float:
		result->SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
		break;
	case Audio::SampleType::Unknown:
		result->SubFormat = KSDATAFORMAT_SUBTYPE_NONE;
		break;
	}
	return result;
}

/// <summary>
/// Converts a <c>WAVEFORMATEXTENSIBLE</c> structure to an <c>Audio::Format</c>. Fields past
/// <c>Format</c> are only read if <c>Format.wFormatTag</c> says they are present.
/// </summary>
inline Audio::Format toAudioFormat(const WAVEFORMATEXTENSIBLE& waveFormat) {
	Audio::Format format;
	format.sampleRate = waveFormat.Format.nSamplesPerSec;
	format.channelCount = waveFormat.Format.nChannels;
	format.sampleSize = waveFormat.Format.wBitsPerSample;
	const bool extensible = WAVE_FORMAT_EXTENSIBLE == waveFormat.Format.wFormatTag;
	if (extensible) {
		format.channelMask = waveFormat.dwChannelMask;
	}
	if (extensible ? IsEqualGUID(waveFormat.SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT)
		: WAVE_FORMAT_IEEE_FLOAT == waveFormat.Format.wFormatTag) {
		format.sampleType = Audio::SampleType::Float;
	} else if (extensible ? IsEqualGUID(waveFormat.SubFormat, KSDATAFORMAT_SUBTYPE_PCM)
		: WAVE_FORMAT_PCM == waveFormat.Format.wFormatTag) {
		// Wave formats do not distinguish signed from unsigned integer PCM;
		// the WASAPI convention is signed integers.
		format.sampleType = Audio::SampleType::SignedInt;
	} else {
		format.sampleType = Audio::SampleType::Unknown;
	}
	// PCM wave formats are little-endian.
	format.byteOrder = Util::Endian::Little;
	return format;
}