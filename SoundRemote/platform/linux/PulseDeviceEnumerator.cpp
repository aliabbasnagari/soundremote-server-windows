#include "PulseDeviceEnumerator.h"

#include <utility>

#include "common/Util.h"
#include "platform/linux/PulseContext.h"
#include "portable/AudioError.h"

namespace {
	struct Query {
		const PulseContext& pulse;
		std::list<EndpointDevice> playback;
		std::list<EndpointDevice> recording;
		std::string defaultSink;
		std::string defaultSource;
		std::optional<std::wstring> defaultPlaybackId;
		std::optional<std::wstring> defaultRecordingId;
	};

	void onServerInfo(pa_context*, const pa_server_info* info, void* userData) {
		auto* query = static_cast<Query*>(userData);
		if (info) {
			query->defaultSink = info->default_sink_name ? info->default_sink_name : "";
			query->defaultSource = info->default_source_name ? info->default_source_name : "";
		}
		query->pulse.signal();
	}

	void onSinkInfo(pa_context*, const pa_sink_info* info, int endOfList, void* userData) {
		auto* query = static_cast<Query*>(userData);
		if (endOfList || !info) {
			query->pulse.signal();
			return;
		}
		if (!info->monitor_source_name) { return; }
		const auto id = Util::fromUtf8(info->monitor_source_name);
		query->playback.push_back({ Util::fromUtf8(info->description), id });
		if (query->defaultSink == info->name) {
			query->defaultPlaybackId = id;
		}
	}

	void onSourceInfo(pa_context*, const pa_source_info* info, int endOfList, void* userData) {
		auto* query = static_cast<Query*>(userData);
		if (endOfList || !info) {
			query->pulse.signal();
			return;
		}
		// Monitors are listed as playback devices
		if (info->monitor_of_sink != PA_INVALID_INDEX) { return; }
		const auto id = Util::fromUtf8(info->name);
		query->recording.push_back({ Util::fromUtf8(info->description), id });
		if (query->defaultSource == info->name) {
			query->defaultRecordingId = id;
		}
	}
}

PulseDeviceEnumerator::PulseDeviceEnumerator(std::shared_ptr<PulseContext> pulse,
	boost::asio::io_context& ioContext)
	: SnapshotDeviceEnumerator(ioContext), pulse_(std::move(pulse)) {
}

PulseDeviceEnumerator::~PulseDeviceEnumerator() {
	unregisterDeviceEvents();
}

void PulseDeviceEnumerator::subscribe() {
	const PulseContext::Lock lock(*pulse_);
	pa_context_set_subscribe_callback(pulse_->get(),
		[](pa_context*, pa_subscription_event_type_t, uint32_t, void* userData) {
			static_cast<PulseDeviceEnumerator*>(userData)->onSystemEvent();
		}, this);
	const auto mask = static_cast<pa_subscription_mask_t>(PA_SUBSCRIPTION_MASK_SINK
		| PA_SUBSCRIPTION_MASK_SOURCE | PA_SUBSCRIPTION_MASK_SERVER);
	auto* operation = pa_context_subscribe(pulse_->get(), mask,
		[](pa_context*, int, void* userData) {
			static_cast<const PulseContext*>(userData)->signal();
		}, pulse_.get());
	if (!pulse_->finish(operation)) {
		throw Audio::Error("Couldn't subscribe to audio device events: "
			+ pulse_->lastError() + ".");
	}
}

void PulseDeviceEnumerator::unsubscribe() {
	// Callbacks are called with the lock held
	const PulseContext::Lock lock(*pulse_);
	pa_context_set_subscribe_callback(pulse_->get(), nullptr, nullptr);
}

PulseDeviceEnumerator::Snapshot PulseDeviceEnumerator::takeSnapshot() const {
	Query query{ *pulse_, {}, {}, {}, {}, {}, {} };
	const PulseContext::Lock lock(*pulse_);
	auto* context = pulse_->get();
	// Names of the default devices are needed first, to recognize them in the lists
	const bool done = pulse_->finish(pa_context_get_server_info(context, onServerInfo, &query))
		&& pulse_->finish(pa_context_get_sink_info_list(context, onSinkInfo, &query))
		&& pulse_->finish(pa_context_get_source_info_list(context, onSourceInfo, &query));
	if (!done) {
		throw Audio::Error("Couldn't get the list of audio devices: " + pulse_->lastError() + ".");
	}
	return { std::move(query.playback), std::move(query.recording),
		std::move(query.defaultPlaybackId), std::move(query.defaultRecordingId) };
}
