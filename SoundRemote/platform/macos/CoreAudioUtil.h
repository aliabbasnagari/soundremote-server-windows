#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <CoreAudio/CoreAudio.h>
#import <Foundation/Foundation.h>
#include <dispatch/dispatch.h>

#include "portable/IDeviceEnumerator.h"

/// <summary>
/// Access to the CoreAudio devices. Can only be included in Objective-C++ files.
/// </summary>
namespace CoreAudio {
	/// Unique ids of the devices that SoundRemote creates start with this.
	inline constexpr auto ownDevicePrefix = L"SoundRemote-";

	/// <summary>
	/// Identifies a device in the app. A device can have both inputs and outputs, so its CoreAudio
	/// unique id is not enough.
	/// </summary>
	struct DeviceId {
		DeviceFlow flow;
		std::wstring uid;

		std::wstring toString() const;
		static std::optional<DeviceId> parse(const std::wstring& text);
	};

	/// Error code as text. Most codes are four characters.
	std::string describe(OSStatus status);

	AudioObjectPropertyAddress address(AudioObjectPropertySelector selector,
		AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal);

	/// Gets a property of a simple type.
	template<typename T>
	std::optional<T> get(AudioObjectID object, AudioObjectPropertySelector selector,
		AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal) {
		const auto property = address(selector, scope);
		T value{};
		UInt32 size = sizeof(value);
		if (AudioObjectGetPropertyData(object, &property, 0, nullptr, &size, &value) != noErr
			|| size != sizeof(value)) {
			return std::nullopt;
		}
		return value;
	}

	std::vector<AudioObjectID> getObjects(AudioObjectID object,
		AudioObjectPropertySelector selector,
		AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal);
	std::optional<std::wstring> getString(AudioObjectID object,
		AudioObjectPropertySelector selector);

	std::optional<AudioObjectID> findDevice(const std::wstring& uid);
	bool hasStreams(AudioObjectID device, AudioObjectPropertyScope scope);
	/// Consists of other devices, for example a Multi-Output Device.
	bool isAggregate(AudioObjectID device);
	std::vector<std::wstring> getSubDeviceUids(AudioObjectID aggregateDevice);
	/// A virtual device whose input is what apps play to its output, like BlackHole.
	bool isLoopback(AudioObjectID device);

	/// True if macOS can capture what is played on any device (14.2 and newer).
	bool canTapPlayback();

	/// <summary>
	/// Converts audio of a device to interleaved stereo. Takes the first two channels, and plays a
	/// single one on both sides.
	/// </summary>
	std::vector<float> toStereo(const AudioBufferList& audio);

	/// <summary>
	/// Calls a function on a serial queue when a property changes. It isn't running and won't be
	/// called after the destructor returns, which must not run on the queue.
	/// </summary>
	class PropertyListener {
	public:
		PropertyListener(AudioObjectID object, AudioObjectPropertySelector selector,
			dispatch_queue_t queue, std::function<void()> callback);
		~PropertyListener();
		PropertyListener(const PropertyListener&) = delete;
		PropertyListener& operator=(const PropertyListener&) = delete;

		/// False if the property can't be observed.
		bool isActive() const { return block_ != nil; }
	private:
		const AudioObjectID object_;
		const AudioObjectPropertyAddress address_;
		const dispatch_queue_t queue_;
		AudioObjectPropertyListenerBlock block_;
	};
}
