#pragma once

#include <span>
#include <vector>

#include "portable/AudioFormat.h"
#include "portable/IResampler.h"

struct soxr;

/// <summary>
/// soxr-based resampler used on every platform. soxr performs the sample-rate and
/// sample-format conversion; channel-count conversion (upmix/downmix) happens around it
/// because soxr resamples a fixed channel count.
/// </summary>
class SoxrResampler final : public IResampler {
public:
	SoxrResampler(const Audio::Format& inputFormat, const Audio::Format& outputFormat);
	~SoxrResampler() override;

	// IResampler

	void configure(const Audio::Format& inputFormat, const Audio::Format& outputFormat) override;
	void process(const std::span<const char>& input, std::vector<char>& output) override;

private:
	soxr* resampler_ = nullptr;
	Audio::Format inputFormat_;
	Audio::Format outputFormat_;
	std::vector<char> converted_;
	std::vector<char> soxrOutput_;
};