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
/// Converts a <c>WAVEFORMATEXTENSIBLE</c> structure to an <c>Audio::Format</c>.
/// </summary>
inline Audio::Format toAudioFormat(const WAVEFORMATEXTENSIBLE& waveFormat) {
	Audio::Format format;
	format.sampleRate = waveFormat.Format.nSamplesPerSec;
	format.channelCount = waveFormat.Format.nChannels;
	format.sampleSize = waveFormat.Format.wBitsPerSample;
	if (IsEqualGUID(waveFormat.SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT)) {
		format.sampleType = Audio::SampleType::Float;
	} else if (IsEqualGUID(waveFormat.SubFormat, KSDATAFORMAT_SUBTYPE_PCM)) {
		// WAVEFORMATEXTENSIBLE does not distinguish signed from unsigned integer PCM;
		// the WASAPI convention is signed integers.
		format.sampleType = Audio::SampleType::SignedInt;
	} else {
		format.sampleType = Audio::SampleType::Unknown;
	}
	// PCM wave formats are little-endian.
	format.byteOrder = Util::Endian::Little;
	return format;
}