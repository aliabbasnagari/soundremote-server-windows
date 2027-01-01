#include "pch.h"

#include <stdexcept>
#include <string>
#include <vector>

#include <boost/asio/io_context.hpp>

#include "platform/macos/CoreAudioCapture.h"
#include "platform/macos/CoreAudioDeviceEnumerator.h"
#include "platform/macos/CoreAudioUtil.h"
#include "portable/AudioError.h"

// Computers that run these tests can have no audio devices, and nobody to answer permission
// requests. So nothing is captured here.
namespace {
	using testing::ElementsAre;
	using testing::IsEmpty;

	AudioBuffer bufferOf(std::vector<float>& samples, UInt32 channelCount) {
		return { channelCount, static_cast<UInt32>(samples.size() * sizeof(float)), samples.data() };
	}

	TEST(CoreAudioTest, DeviceIdIsParsed) {
		for (const auto flow : { DeviceFlow::render, DeviceFlow::capture }) {
			const auto text = CoreAudio::DeviceId{ flow, L"AppleHDA:1" }.toString();
			const auto id = CoreAudio::DeviceId::parse(text);
			ASSERT_TRUE(id);
			EXPECT_EQ(id->flow, flow);
			EXPECT_EQ(id->uid, L"AppleHDA:1");
		}
		EXPECT_FALSE(CoreAudio::DeviceId::parse(L"AppleHDA:1"));
	}

	TEST(CoreAudioTest, DescribesErrors) {
		EXPECT_EQ(CoreAudio::describe(kAudioHardwareBadDeviceError), "error '!dev'");
		EXPECT_EQ(CoreAudio::describe(-50), "error -50");
	}

	TEST(CoreAudioTest, ConvertsToStereo) {
		std::vector<float> samples{ 1, 2, 3, 4, 5, 6 };
		AudioBufferList list{ 1, { bufferOf(samples, 2) } };
		EXPECT_THAT(CoreAudio::toStereo(list), ElementsAre(1, 2, 3, 4, 5, 6));
		list.mBuffers[0] = bufferOf(samples, 1);
		EXPECT_THAT(CoreAudio::toStereo(list), ElementsAre(1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6));
		list.mBuffers[0] = bufferOf(samples, 3);
		EXPECT_THAT(CoreAudio::toStereo(list), ElementsAre(1, 2, 4, 5));
		list.mBuffers[0].mData = nullptr;
		EXPECT_THAT(CoreAudio::toStereo(list), IsEmpty());
		list.mNumberBuffers = 0;
		EXPECT_THAT(CoreAudio::toStereo(list), IsEmpty());
	}

	TEST(CoreAudioTest, ConvertsSeparateChannelsToStereo) {
		std::vector<float> left{ 1, 2 };
		std::vector<float> right{ 3, 4 };
		// The list has place for one buffer, the others follow it
		struct {
			AudioBufferList list;
			AudioBuffer second;
		} buffers{ { 2, { bufferOf(left, 1) } }, bufferOf(right, 1) };
		EXPECT_THAT(CoreAudio::toStereo(buffers.list), ElementsAre(1, 3, 2, 4));
	}

	TEST(CoreAudioTest, EnumeratesDevices) {
		boost::asio::io_context context;
		CoreAudioDeviceEnumerator enumerator(context);
		for (const auto flow : { DeviceFlow::render, DeviceFlow::capture }) {
			const auto defaultId = enumerator.getDefaultDeviceId(flow);
			bool defaultFound = !defaultId;
			for (const auto& device : enumerator.getEndpointDevices(flow)) {
				EXPECT_FALSE(device.name.empty());
				const auto id = CoreAudio::DeviceId::parse(device.id);
				ASSERT_TRUE(id);
				EXPECT_EQ(id->flow, flow);
				EXPECT_TRUE(CoreAudio::findDevice(id->uid));
				defaultFound = defaultFound || device.id == defaultId;
			}
			EXPECT_TRUE(defaultFound);
		}
	}

	TEST(CoreAudioTest, SubscribesToDeviceEvents) {
		struct Listener final : IDeviceEvents {
			void onDeviceAdded() override {}
			void onDeviceRemoved(const std::wstring&) override {}
			void onDefaultDeviceChanged(const DeviceFlow,
				const std::optional<std::wstring>&) override {}
		} listener;
		boost::asio::io_context context;
		CoreAudioDeviceEnumerator enumerator(context);
		enumerator.registerDeviceEvents(&listener);
		enumerator.unregisterDeviceEvents();
		context.poll();
	}

	TEST(CoreAudioTest, CaptureOfUnknownDeviceFails) {
		boost::asio::io_context context;
		CoreAudioCapture capture(context, []() {}, [](const std::string&) {});
		for (const auto* id : { L"playback:no such device", L"recording:no such device", L"" }) {
			EXPECT_THROW(capture.startCapture(id, {}, [](std::span<const char>) {}), Audio::Error);
		}
		EXPECT_EQ(capture.getPeakValue(), -1.0f);
		capture.stopCapture();
	}
}
