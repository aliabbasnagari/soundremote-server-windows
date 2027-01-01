#include "PulseDeviceEnumerator.h"

#include <algorithm>
#include <utility>

#include <boost/asio/post.hpp>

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

	bool contains(const std::list<EndpointDevice>& devices, const std::wstring& id) {
		return std::any_of(devices.begin(), devices.end(),
			[&](const EndpointDevice& device) { return device.id == id; });
	}
}

PulseDeviceEnumerator::PulseDeviceEnumerator(std::shared_ptr<PulseContext> pulse,
	boost::asio::io_context& ioContext) : pulse_(std::move(pulse)), ioContext_(ioContext) {
}

PulseDeviceEnumerator::~PulseDeviceEnumerator() {
	unregisterDeviceEvents();
}

std::list<EndpointDevice> PulseDeviceEnumerator::getEndpointDevices(const DeviceFlow flow) {
	auto snapshot = takeSnapshot();
	return DeviceFlow::render == flow ? snapshot.playback : snapshot.recording;
}

std::optional<std::wstring> PulseDeviceEnumerator::getDefaultDeviceId(const DeviceFlow flow) {
	const auto snapshot = takeSnapshot();
	return DeviceFlow::render == flow ? snapshot.defaultPlaybackId : snapshot.defaultRecordingId;
}

void PulseDeviceEnumerator::registerDeviceEvents(IDeviceEvents* listener) {
	unregisterDeviceEvents();
	subscription_ = std::make_shared<Subscription>();
	subscription_->listener = listener;
	{
		const PulseContext::Lock lock(*pulse_);
		pa_context_set_subscribe_callback(pulse_->get(),
			[](pa_context*, pa_subscription_event_type_t, uint32_t, void* userData) {
				static_cast<PulseDeviceEnumerator*>(userData)->onServerEvent();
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
	// Taken after subscribing so that no change is missed in between
	subscription_->lastSeen = takeSnapshot();
}

void PulseDeviceEnumerator::unregisterDeviceEvents() {
	if (!subscription_) { return; }
	const PulseContext::Lock lock(*pulse_);
	pa_context_set_subscribe_callback(pulse_->get(), nullptr, nullptr);
	subscription_.reset();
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

// Called on the PulseAudio thread with the lock held, so subscription_ can't be reset meanwhile.
void PulseDeviceEnumerator::onServerEvent() {
	if (!subscription_ || subscription_->refreshPending.exchange(true)) { return; }
	boost::asio::post(ioContext_, [this, weak = std::weak_ptr<Subscription>(subscription_)]() {
		const auto subscription = weak.lock();
		if (!subscription) { return; }
		// Reset first: an event that arrives during the refresh needs another one
		subscription->refreshPending = false;
		refresh();
	});
}

void PulseDeviceEnumerator::refresh() {
	// The server reports device indexes, not names, and an index can't be resolved once the device
	// is removed. So compare the device lists instead.
	const auto subscription = subscription_;
	const auto current = takeSnapshot();
	const auto previous = std::exchange(subscription->lastSeen, current);
	auto* listener = subscription->listener;

	for (const auto& [before, now] : { std::pair{ &previous.playback, &current.playback },
		std::pair{ &previous.recording, &current.recording } }) {
		for (const auto& device : *before) {
			if (!contains(*now, device.id)) { listener->onDeviceRemoved(device.id); }
		}
	}
	const auto hasNew = [](const auto& before, const auto& now) {
		return std::any_of(now.begin(), now.end(),
			[&](const EndpointDevice& device) { return !contains(before, device.id); });
	};
	if (hasNew(previous.playback, current.playback)
		|| hasNew(previous.recording, current.recording)) {
		listener->onDeviceAdded();
	}
	if (previous.defaultPlaybackId != current.defaultPlaybackId) {
		listener->onDefaultDeviceChanged(DeviceFlow::render, current.defaultPlaybackId);
	}
	if (previous.defaultRecordingId != current.defaultRecordingId) {
		listener->onDefaultDeviceChanged(DeviceFlow::capture, current.defaultRecordingId);
	}
}
