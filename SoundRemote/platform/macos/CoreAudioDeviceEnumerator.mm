#include "CoreAudioDeviceEnumerator.h"

#include <algorithm>
#include <list>
#include <optional>
#include <string>

#include "platform/macos/CoreAudioUtil.h"
#include "portable/AudioError.h"

namespace {
	/// <summary>
	/// Finds the playback device to capture to get what is played on the default one.
	/// </summary>
	std::optional<std::wstring> findDefaultPlaybackUid() {
		const auto device = CoreAudio::get<AudioObjectID>(kAudioObjectSystemObject,
			kAudioHardwarePropertyDefaultOutputDevice);
		if (!device || kAudioObjectUnknown == *device) { return std::nullopt; }
		if (CoreAudio::canTapPlayback() || CoreAudio::isLoopback(*device)) {
			return CoreAudio::getString(*device, kAudioDevicePropertyDeviceUID);
		}
		// To hear the audio too, people use a Multi-Output Device with the speakers and BlackHole
		if (CoreAudio::isAggregate(*device)) {
			for (const auto& uid : CoreAudio::getSubDeviceUids(*device)) {
				const auto subDevice = CoreAudio::findDevice(uid);
				if (subDevice && CoreAudio::isLoopback(*subDevice)) { return uid; }
			}
		}
		return std::nullopt;
	}

	std::optional<std::wstring> findDefaultRecordingUid() {
		const auto device = CoreAudio::get<AudioObjectID>(kAudioObjectSystemObject,
			kAudioHardwarePropertyDefaultInputDevice);
		if (!device || kAudioObjectUnknown == *device) { return std::nullopt; }
		return CoreAudio::getString(*device, kAudioDevicePropertyDeviceUID);
	}

	/// Returns the id of a default device if it is in the list.
	std::optional<std::wstring> findId(const std::list<EndpointDevice>& devices, DeviceFlow flow,
		const std::optional<std::wstring>& uid) {
		if (!uid) { return std::nullopt; }
		const auto id = CoreAudio::DeviceId{ flow, *uid }.toString();
		const bool found = std::any_of(devices.begin(), devices.end(),
			[&](const EndpointDevice& device) { return device.id == id; });
		return found ? std::optional(id) : std::nullopt;
	}
}

struct CoreAudioDeviceEnumerator::Listeners {
	dispatch_queue_t queue = dispatch_queue_create("SoundRemote.devices", DISPATCH_QUEUE_SERIAL);
	std::list<CoreAudio::PropertyListener> items;
};

CoreAudioDeviceEnumerator::CoreAudioDeviceEnumerator(boost::asio::io_context& ioContext)
	: SnapshotDeviceEnumerator(ioContext) {
}

CoreAudioDeviceEnumerator::~CoreAudioDeviceEnumerator() {
	unregisterDeviceEvents();
}

CoreAudioDeviceEnumerator::Snapshot CoreAudioDeviceEnumerator::takeSnapshot() const {
	Snapshot snapshot;
	const bool canTap = CoreAudio::canTapPlayback();
	for (const auto device : CoreAudio::getObjects(kAudioObjectSystemObject,
		kAudioHardwarePropertyDevices)) {
		const auto uid = CoreAudio::getString(device, kAudioDevicePropertyDeviceUID);
		if (!uid || uid->starts_with(CoreAudio::ownDevicePrefix)
			|| CoreAudio::get<UInt32>(device, kAudioDevicePropertyIsHidden).value_or(0) != 0) {
			continue;
		}
		const auto name = CoreAudio::getString(device, kAudioObjectPropertyName).value_or(*uid);
		const bool isPlayback = canTap
			? CoreAudio::hasStreams(device, kAudioObjectPropertyScopeOutput)
			: CoreAudio::isLoopback(device);
		if (isPlayback) {
			snapshot.playback.push_back(
				{ name, CoreAudio::DeviceId{ DeviceFlow::render, *uid }.toString() });
		}
		// Without taps a loopback device would be the same in both lists
		if (CoreAudio::hasStreams(device, kAudioObjectPropertyScopeInput)
			&& (canTap || !isPlayback)) {
			snapshot.recording.push_back(
				{ name, CoreAudio::DeviceId{ DeviceFlow::capture, *uid }.toString() });
		}
	}
	snapshot.defaultPlaybackId = findId(snapshot.playback, DeviceFlow::render,
		findDefaultPlaybackUid());
	snapshot.defaultRecordingId = findId(snapshot.recording, DeviceFlow::capture,
		findDefaultRecordingUid());
	return snapshot;
}

void CoreAudioDeviceEnumerator::subscribe() {
	listeners_ = std::make_unique<Listeners>();
	for (const AudioObjectPropertySelector selector : { kAudioHardwarePropertyDevices,
		kAudioHardwarePropertyDefaultOutputDevice, kAudioHardwarePropertyDefaultInputDevice }) {
		const auto& listener = listeners_->items.emplace_back(kAudioObjectSystemObject, selector,
			listeners_->queue, [this]() { onSystemEvent(); });
		if (!listener.isActive()) {
			throw Audio::Error("Couldn't subscribe to audio device events.");
		}
	}
}

void CoreAudioDeviceEnumerator::unsubscribe() {
	listeners_.reset();
}
