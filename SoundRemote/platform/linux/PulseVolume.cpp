#include "PulseVolume.h"

#include <optional>
#include <utility>

#include "platform/linux/PulseContext.h"

namespace {
	constexpr auto defaultSink = "@DEFAULT_SINK@";
	constexpr pa_volume_t step = PA_VOLUME_NORM / 20;

	struct Sink {
		pa_cvolume volume;
		bool muted;
	};

	struct Request {
		const PulseContext& pulse;
		std::optional<Sink> sink;
		bool succeeded = false;
	};

	void onSuccess(pa_context*, int success, void* userData) {
		auto* request = static_cast<Request*>(userData);
		request->succeeded = success != 0;
		request->pulse.signal();
	}

	// The functions below must be called with the lock held.

	std::optional<Sink> getSink(const PulseContext& pulse) {
		Request request{ pulse, {} };
		pulse.finish(pa_context_get_sink_info_by_name(pulse.get(), defaultSink,
			[](pa_context*, const pa_sink_info* info, int endOfList, void* userData) {
				auto* result = static_cast<Request*>(userData);
				if (endOfList || !info) {
					result->pulse.signal();
				} else {
					result->sink = Sink{ info->volume, info->mute != 0 };
				}
			}, &request));
		return request.sink;
	}

	bool setVolume(const PulseContext& pulse, const pa_cvolume& volume) {
		Request request{ pulse, {} };
		return pulse.finish(pa_context_set_sink_volume_by_name(pulse.get(), defaultSink, &volume,
			onSuccess, &request)) && request.succeeded;
	}

	bool setMuted(const PulseContext& pulse, bool muted) {
		Request request{ pulse, {} };
		return pulse.finish(pa_context_set_sink_mute_by_name(pulse.get(), defaultSink, muted,
			onSuccess, &request)) && request.succeeded;
	}
}

PulseVolume::PulseVolume(std::shared_ptr<PulseContext> pulse) : pulse_(std::move(pulse)) {
}

bool PulseVolume::raise() {
	const PulseContext::Lock lock(*pulse_);
	auto sink = getSink(*pulse_);
	if (!sink) { return false; }
	// Keep the volume if it was set above 100% elsewhere
	if (pa_cvolume_max(&sink->volume) < PA_VOLUME_NORM) {
		pa_cvolume_inc_clamp(&sink->volume, step, PA_VOLUME_NORM);
		if (!setVolume(*pulse_, sink->volume)) { return false; }
	}
	return !sink->muted || setMuted(*pulse_, false);
}

bool PulseVolume::lower() {
	const PulseContext::Lock lock(*pulse_);
	auto sink = getSink(*pulse_);
	if (!sink) { return false; }
	pa_cvolume_dec(&sink->volume, step);
	return setVolume(*pulse_, sink->volume);
}

bool PulseVolume::toggleMute() {
	const PulseContext::Lock lock(*pulse_);
	const auto sink = getSink(*pulse_);
	return sink && setMuted(*pulse_, !sink->muted);
}
