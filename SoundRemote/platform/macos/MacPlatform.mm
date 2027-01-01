#include "app/Platform.h"

#include <CoreAudio/CoreAudio.h>
#import <Foundation/Foundation.h>

#include <utility>

#include "platform/macos/CoreAudioCapture.h"
#include "platform/macos/CoreAudioDeviceEnumerator.h"
#include "platform/macos/CoreAudioUtil.h"
#include "platform/macos/MacKeystrokeInjector.h"

namespace {
	class MacPlatform final : public Platform {
	public:
		explicit MacPlatform(boost::asio::io_context& ioContext)
			: ioContext_(ioContext), enumerator_(ioContext),
			// Otherwise macOS slows down the app when its window is not visible
			activity_([NSProcessInfo.processInfo
				beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
					| NSActivityLatencyCritical
				reason:@"Streaming audio"]) {
			// Let CoreAudio use its own thread for events. By default they can depend on the event
			// loop of the main thread, which the terminal version doesn't have.
			const auto address = CoreAudio::address(kAudioHardwarePropertyRunLoop);
			CFRunLoopRef runLoop = nullptr;
			AudioObjectSetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr,
				sizeof(runLoop), &runLoop);
		}

		~MacPlatform() override {
			[NSProcessInfo.processInfo endActivity:activity_];
		}

		// Platform

		IDeviceEnumerator& deviceEnumerator() override { return enumerator_; }

		std::optional<std::string> playbackProblem() override {
			if (CoreAudio::canTapPlayback()
				|| enumerator_.getDefaultDeviceId(DeviceFlow::render)) {
				return std::nullopt;
			}
			if (enumerator_.getEndpointDevices(DeviceFlow::render).empty()) {
				return "To stream what this Mac plays, update it to macOS 14.2 or install BlackHole "
					"(https://existential.audio/blackhole) and start SoundRemote again.";
			}
			return "To stream what this Mac plays, select BlackHole, or a Multi-Output Device that "
				"includes it, as the sound output of the Mac.";
		}

		std::unique_ptr<IAudioCaptureBackend> createCapture(std::function<void()> restart,
			Report report) override {
			return std::make_unique<CoreAudioCapture>(ioContext_, std::move(restart),
				std::move(report));
		}

		std::unique_ptr<IKeystrokeInjector> createKeystrokeInjector(Settings&, Report report)
			override {
			return std::make_unique<MacKeystrokeInjector>(std::move(report));
		}

	private:
		boost::asio::io_context& ioContext_;
		CoreAudioDeviceEnumerator enumerator_;
		const id<NSObject> activity_;
	};
}

std::unique_ptr<Platform> Platform::create(boost::asio::io_context& ioContext) {
	return std::make_unique<MacPlatform>(ioContext);
}

std::filesystem::path Platform::defaultConfigPath() {
	return std::filesystem::path(NSHomeDirectory().UTF8String) / "Library"
		/ "Application Support" / "SoundRemote" / "settings.ini";
}

const char* Platform::defaultConfigDescription() {
	return "~/Library/Application Support/SoundRemote/settings.ini";
}
