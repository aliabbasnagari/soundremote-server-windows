#pragma once

#include <span>
#include <vector>

#include "portable/AudioFormat.h"
#include "portable/IResampler.h"

struct soxr;

/// <summary>
/// soxr-based resampler used on every platform. soxr performs the sample-rate and
/// sample-format conversion; channel-count conversion (upmix/downmix) happens before it
/// because soxr resamples a fixed channel count.
/// </summary>
class SoxrResampler final : public IResampler {
public:
	SoxrResampler(const Audio::Format& inputFormat, const Audio::Format& outputFormat);
	~SoxrResampler() override;

	SoxrResampler(const SoxrResampler&) = delete;
	SoxrResampler& operator=(const SoxrResampler&) = delete;

	// IResampler

	void configure(const Audio::Format& inputFormat, const Audio::Format& outputFormat) override;
	void process(const std::span<const char>& input, std::vector<char>& output) override;

private:
	soxr* resampler_ = nullptr;
	Audio::Format inputFormat_;
	Audio::Format outputFormat_;
	// Gains, row per output channel, column per input channel. Empty if the channel counts match.
	std::vector<double> mixMatrix_;
	std::vector<char> mixed_;
	std::vector<char> soxrOutput_;
};
