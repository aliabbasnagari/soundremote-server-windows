#include "CoreAudioUtil.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <utility>

#include "common/Util.h"

namespace {
	constexpr std::wstring_view playbackPrefix = L"playback:";
	constexpr std::wstring_view recordingPrefix = L"recording:";
}

std::wstring CoreAudio::DeviceId::toString() const {
	return std::wstring(DeviceFlow::render == flow ? playbackPrefix : recordingPrefix) + uid;
}

std::optional<CoreAudio::DeviceId> CoreAudio::DeviceId::parse(const std::wstring& text) {
	if (text.starts_with(playbackPrefix)) {
		return DeviceId{ DeviceFlow::render, text.substr(playbackPrefix.size()) };
	}
	if (text.starts_with(recordingPrefix)) {
		return DeviceId{ DeviceFlow::capture, text.substr(recordingPrefix.size()) };
	}
	return std::nullopt;
}

std::string CoreAudio::describe(const OSStatus status) {
	const auto code = static_cast<UInt32>(status);
	std::string text;
	for (const int shift : { 24, 16, 8, 0 }) {
		text += static_cast<char>((code >> shift) & 0xFF);
	}
	const bool isText = std::all_of(text.begin(), text.end(),
		[](unsigned char symbol) { return symbol < 0x80 && std::isprint(symbol); });
	return "error " + (isText ? "'" + text + "'" : std::to_string(status));
}

AudioObjectPropertyAddress CoreAudio::address(const AudioObjectPropertySelector selector,
	const AudioObjectPropertyScope scope) {
	return { selector, scope, kAudioObjectPropertyElementMain };
}

std::vector<AudioObjectID> CoreAudio::getObjects(const AudioObjectID object,
	const AudioObjectPropertySelector selector, const AudioObjectPropertyScope scope) {
	const auto property = address(selector, scope);
	UInt32 size = 0;
	if (AudioObjectGetPropertyDataSize(object, &property, 0, nullptr, &size) != noErr) { return {}; }
	std::vector<AudioObjectID> objects(size / sizeof(AudioObjectID));
	if (objects.empty()) { return {}; }
	if (AudioObjectGetPropertyData(object, &property, 0, nullptr, &size, objects.data()) != noErr) {
		return {};
	}
	// A device could be removed in between
	objects.resize(size / sizeof(AudioObjectID));
	return objects;
}

std::optional<std::wstring> CoreAudio::getString(const AudioObjectID object,
	const AudioObjectPropertySelector selector) {
	const auto value = get<CFStringRef>(object, selector);
	if (!value || !*value) { return std::nullopt; }
	NSString* text = CFBridgingRelease(*value);
	const char* utf8 = text.UTF8String;
	if (!utf8) { return std::nullopt; }
	return Util::fromUtf8(utf8);
}

std::optional<AudioObjectID> CoreAudio::findDevice(const std::wstring& uid) {
	for (const auto device : getObjects(kAudioObjectSystemObject, kAudioHardwarePropertyDevices)) {
		if (getString(device, kAudioDevicePropertyDeviceUID) == uid) { return device; }
	}
	return std::nullopt;
}

bool CoreAudio::hasStreams(const AudioObjectID device, const AudioObjectPropertyScope scope) {
	return !getObjects(device, kAudioDevicePropertyStreams, scope).empty();
}

bool CoreAudio::isAggregate(const AudioObjectID device) {
	return get<UInt32>(device, kAudioDevicePropertyTransportType)
		== UInt32{ kAudioDeviceTransportTypeAggregate };
}

std::vector<std::wstring> CoreAudio::getSubDeviceUids(const AudioObjectID aggregateDevice) {
	const auto value = get<CFArrayRef>(aggregateDevice,
		kAudioAggregateDevicePropertyFullSubDeviceList);
	if (!value || !*value) { return {}; }
	NSArray* list = CFBridgingRelease(*value);
	std::vector<std::wstring> uids;
	for (NSString* uid in list) {
		uids.push_back(Util::fromUtf8(uid.UTF8String));
	}
	return uids;
}

bool CoreAudio::isLoopback(const AudioObjectID device) {
	return get<UInt32>(device, kAudioDevicePropertyTransportType)
			== UInt32{ kAudioDeviceTransportTypeVirtual }
		&& hasStreams(device, kAudioObjectPropertyScopeInput)
		&& hasStreams(device, kAudioObjectPropertyScopeOutput);
}

bool CoreAudio::canTapPlayback() {
	if (@available(macOS 14.2, *)) { return true; }
	return false;
}

std::vector<float> CoreAudio::toStereo(const AudioBufferList& audio) {
	if (audio.mNumberBuffers == 0) { return {}; }
	const AudioBuffer& first = audio.mBuffers[0];
	const size_t leftStep = first.mNumberChannels;
	if (!first.mData || leftStep == 0) { return {}; }
	const auto* left = static_cast<const float*>(first.mData);
	size_t frameCount = first.mDataByteSize / sizeof(float) / leftStep;
	const float* right = leftStep > 1 ? left + 1 : left;
	size_t rightStep = leftStep;
	if (1 == leftStep && audio.mNumberBuffers > 1) {
		// Every channel is in its own buffer
		const AudioBuffer& second = audio.mBuffers[1];
		if (second.mData && second.mNumberChannels > 0) {
			right = static_cast<const float*>(second.mData);
			rightStep = second.mNumberChannels;
			frameCount = std::min<size_t>(frameCount,
				second.mDataByteSize / sizeof(float) / rightStep);
		}
	}
	std::vector<float> stereo(frameCount * 2);
	for (size_t frame = 0; frame < frameCount; ++frame) {
		stereo[frame * 2] = left[frame * leftStep];
		stereo[frame * 2 + 1] = right[frame * rightStep];
	}
	return stereo;
}

CoreAudio::PropertyListener::PropertyListener(const AudioObjectID object,
	const AudioObjectPropertySelector selector, dispatch_queue_t queue,
	std::function<void()> callback)
	: object_(object), address_(address(selector)), queue_(queue), block_(nil) {
	AudioObjectPropertyListenerBlock block = ^(UInt32, const AudioObjectPropertyAddress*) {
		callback();
	};
	if (AudioObjectAddPropertyListenerBlock(object_, &address_, queue_, block) == noErr) {
		block_ = block;
	}
}

CoreAudio::PropertyListener::~PropertyListener() {
	if (!block_) { return; }
	AudioObjectRemovePropertyListenerBlock(object_, &address_, queue_, block_);
	// Waits for the calls that are already in the queue
	dispatch_sync(queue_, ^{});
}
