#pragma once

#include <span>
#include <vector>

#include "portable/AudioFormat.h"

/// <summary>
/// Audio resampler. One implementation per platform (Media Foundation on Windows until
/// Phase 3 replaces it with soxr, soxr elsewhere).
/// </summary>
struct IResampler {
	virtual ~IResampler() = default;

	/// <summary>
	/// Configures the resampler for the given input and output formats.
	/// </summary>
	virtual void configure(
		const Audio::Format& inputFormat,
		const Audio::Format& outputFormat
	) = 0;

	/// <summary>
	/// Resamples <c>input</c> PCM and appends the result to <c>output</c>.
	/// </summary>
	virtual void process(
		const std::span<const char>& input,
		std::vector<char>& output
	) = 0;
};