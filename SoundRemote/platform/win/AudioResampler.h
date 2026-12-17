#pragma once

#include <atlbase.h>

#include <span>
#include <vector>

#include "portable/AudioFormat.h"
#include "portable/IResampler.h"

struct IMFTransform;

class AudioResampler : public IResampler {
public:
	AudioResampler(const Audio::Format& inputFormat, const Audio::Format& outputFormat);
	~AudioResampler() override;

	// IResampler

	void configure(const Audio::Format& inputFormat, const Audio::Format& outputFormat) override;
	void process(const std::span<const char>& input, std::vector<char>& output) override;

private:
	CComPtr<IMFTransform> transform_;
	double outBufferSizeMultiplier_ = 0.0;
};