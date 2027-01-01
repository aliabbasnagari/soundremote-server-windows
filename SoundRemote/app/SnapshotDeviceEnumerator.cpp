#include "SnapshotDeviceEnumerator.h"

#include <algorithm>
#include <utility>

#include <boost/asio/post.hpp>

namespace {
	bool contains(const std::list<EndpointDevice>& devices, const std::wstring& id) {
		return std::any_of(devices.begin(), devices.end(),
			[&](const EndpointDevice& device) { return device.id == id; });
	}
}

SnapshotDeviceEnumerator::SnapshotDeviceEnumerator(boost::asio::io_context& ioContext)
	: ioContext_(ioContext) {
}

std::list<EndpointDevice> SnapshotDeviceEnumerator::getEndpointDevices(const DeviceFlow flow) {
	auto snapshot = takeSnapshot();
	return DeviceFlow::render == flow ? snapshot.playback : snapshot.recording;
}

std::optional<std::wstring> SnapshotDeviceEnumerator::getDefaultDeviceId(const DeviceFlow flow) {
	const auto snapshot = takeSnapshot();
	return DeviceFlow::render == flow ? snapshot.defaultPlaybackId : snapshot.defaultRecordingId;
}

void SnapshotDeviceEnumerator::registerDeviceEvents(IDeviceEvents* listener) {
	unregisterDeviceEvents();
	subscription_ = std::make_shared<Subscription>();
	subscription_->listener = listener;
	subscribe();
	// Taken after subscribing so that no change is missed in between
	subscription_->lastSeen = takeSnapshot();
}

void SnapshotDeviceEnumerator::unregisterDeviceEvents() {
	if (!subscription_) { return; }
	unsubscribe();
	subscription_.reset();
}

void SnapshotDeviceEnumerator::onSystemEvent() {
	if (subscription_->refreshPending.exchange(true)) { return; }
	boost::asio::post(ioContext_, [this, weak = std::weak_ptr<Subscription>(subscription_)]() {
		const auto subscription = weak.lock();
		if (!subscription) { return; }
		// Reset first: an event that arrives during the refresh needs another one
		subscription->refreshPending = false;
		refresh();
	});
}

void SnapshotDeviceEnumerator::refresh() {
	// Both PulseAudio and CoreAudio identify a device in an event by a number, which can't be
	// resolved once the device is removed. So compare the device lists instead.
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
