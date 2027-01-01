#include "ProcessTap.h"

#include <CoreAudio/AudioHardware.h>
#include <CoreAudio/AudioHardwareTapping.h>
#import <CoreAudio/CATapDescription.h>
#import <Foundation/Foundation.h>

#include <chrono>
#include <thread>

#include "common/Util.h"
#include "platform/macos/CoreAudioUtil.h"
#include "portable/AudioError.h"

namespace {
	NSString* toNSString(const std::wstring& text) {
		return @(Util::toUtf8(text).c_str());
	}

	void setSampleRate(const AudioObjectID device, const Float64 rate) {
		const auto address = CoreAudio::address(kAudioDevicePropertyNominalSampleRate);
		if (AudioObjectSetPropertyData(device, &address, 0, nullptr, sizeof(rate), &rate) != noErr) {
			return;
		}
		// It can change a moment later. Wait for it, or it would look like a change made by
		// someone else, after which the capture is restarted.
		for (int i = 0; i < 50; ++i) {
			if (CoreAudio::get<Float64>(device, kAudioDevicePropertyNominalSampleRate) == rate) {
				return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	}
}

ProcessTap::ProcessTap(const AudioObjectID playbackDevice) {
	if (@available(macOS 14.2, *)) {
		const auto uid = CoreAudio::getString(playbackDevice, kAudioDevicePropertyDeviceUID);
		if (!uid) { throw Audio::Error("The audio device is not available."); }

		CATapDescription* description =
			[[CATapDescription alloc] initStereoGlobalTapButExcludeProcesses:@[]];
		description.name = @"SoundRemote";
		[description setPrivate:YES];
		// A tap belongs to a stream of a real device. For a Multi-Output Device capture everything.
		if (!CoreAudio::isAggregate(playbackDevice)) {
			description.deviceUID = toNSString(*uid);
			description.stream = @0;
		}
		auto status = AudioHardwareCreateProcessTap(description, &tap_);
		if (status != noErr || kAudioObjectUnknown == tap_) {
			throw Audio::Error("Couldn't capture the playback device: "
				+ CoreAudio::describe(status) + ".");
		}

		NSString* deviceUid = [toNSString(CoreAudio::ownDevicePrefix)
			stringByAppendingString:NSUUID.UUID.UUIDString];
		NSDictionary* properties = @{
			@kAudioAggregateDeviceNameKey: @"SoundRemote",
			@kAudioAggregateDeviceUIDKey: deviceUid,
			@kAudioAggregateDeviceIsPrivateKey: @YES,
			@kAudioAggregateDeviceTapAutoStartKey: @NO,
			@kAudioAggregateDeviceTapListKey: @[
				@{
					@kAudioSubTapUIDKey: description.UUID.UUIDString,
					@kAudioSubTapDriftCompensationKey: @YES
				}
			]
		};
		status = AudioHardwareCreateAggregateDevice((__bridge CFDictionaryRef)properties, &device_);
		if (status != noErr || kAudioObjectUnknown == device_) {
			destroy();
			throw Audio::Error("Couldn't create a device to capture audio: "
				+ CoreAudio::describe(status) + ".");
		}

		// macOS 14 doesn't resample the audio if the rates are different
		if (const auto rate = CoreAudio::get<Float64>(playbackDevice,
			kAudioDevicePropertyNominalSampleRate)) {
			setSampleRate(device_, *rate);
		}
	} else {
		throw Audio::Error("Capturing playback devices needs macOS 14.2.");
	}
}

ProcessTap::~ProcessTap() {
	destroy();
}

bool ProcessTap::isAllowed() const {
	if (@available(macOS 14.2, *)) {
		// There is no function for it. Changing a tap fails without the permission, so set its
		// description to the same one.
		const auto description = CoreAudio::get<CFTypeRef>(tap_, kAudioTapPropertyDescription);
		if (!description || !*description) { return false; }
		const auto address = CoreAudio::address(kAudioTapPropertyDescription);
		const auto status = AudioObjectSetPropertyData(tap_, &address, 0, nullptr,
			sizeof(*description), &*description);
		CFRelease(*description);
		return noErr == status;
	}
	return false;
}

void ProcessTap::destroy() {
	if (device_ != kAudioObjectUnknown) { AudioHardwareDestroyAggregateDevice(device_); }
	device_ = kAudioObjectUnknown;
	if (@available(macOS 14.2, *)) {
		if (tap_ != kAudioObjectUnknown) { AudioHardwareDestroyProcessTap(tap_); }
	}
	tap_ = kAudioObjectUnknown;
}
