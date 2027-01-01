#include <optional>
#include <string>
#include <vector>

#include <boost/asio/io_context.hpp>

#include "pch.h"
#include "app/SnapshotDeviceEnumerator.h"

namespace {
	using testing::ElementsAre;
	using testing::IsEmpty;

	class FakeEnumerator final : public SnapshotDeviceEnumerator {
	public:
		explicit FakeEnumerator(boost::asio::io_context& ioContext)
			: SnapshotDeviceEnumerator(ioContext) {}
		~FakeEnumerator() override { unregisterDeviceEvents(); }

		void change(const Snapshot& snapshot) {
			devices = snapshot;
			onSystemEvent();
		}

		using SnapshotDeviceEnumerator::Snapshot;
		Snapshot devices;
		bool subscribed = false;

	private:
		Snapshot takeSnapshot() const override { return devices; }
		void subscribe() override { subscribed = true; }
		void unsubscribe() override { subscribed = false; }
	};

	struct Listener final : IDeviceEvents {
		void onDeviceAdded() override { events.push_back(L"added"); }
		void onDeviceRemoved(const std::wstring& id) override { events.push_back(L"removed " + id); }
		void onDefaultDeviceChanged(const DeviceFlow flow,
			const std::optional<std::wstring>& id) override {
			events.push_back((DeviceFlow::render == flow ? L"playback " : L"recording ")
				+ id.value_or(L"none"));
		}
		std::vector<std::wstring> events;
	};

	class SnapshotDeviceEnumeratorTest : public testing::Test {
	protected:
		void SetUp() override {
			enumerator.devices = { { { L"Speakers", L"s" } }, { { L"Microphone", L"m" } },
				L"s", L"m" };
			enumerator.registerDeviceEvents(&listener);
		}
		void poll() {
			context.restart();
			context.poll();
		}
		boost::asio::io_context context;
		FakeEnumerator enumerator{ context };
		Listener listener;
	};

	TEST_F(SnapshotDeviceEnumeratorTest, ReportsAddedDevice) {
		auto devices = enumerator.devices;
		devices.playback.push_back({ L"Headphones", L"h" });
		devices.defaultPlaybackId = L"h";
		enumerator.change(devices);
		EXPECT_THAT(listener.events, IsEmpty()) << "Must be called from the io_context";
		poll();
		EXPECT_THAT(listener.events, ElementsAre(L"added", L"playback h"));
	}

	TEST_F(SnapshotDeviceEnumeratorTest, ReportsRemovedDevice) {
		enumerator.change({ enumerator.devices.playback, {}, L"s", std::nullopt });
		poll();
		EXPECT_THAT(listener.events, ElementsAre(L"removed m", L"recording none"));
	}

	TEST_F(SnapshotDeviceEnumeratorTest, ReportsNothingIfNothingChanged) {
		enumerator.change(enumerator.devices);
		poll();
		EXPECT_THAT(listener.events, IsEmpty());
	}

	TEST_F(SnapshotDeviceEnumeratorTest, HandlesSeveralEventsTogether) {
		const auto before = enumerator.devices;
		enumerator.change({ {}, {}, std::nullopt, std::nullopt });
		enumerator.change(before);
		poll();
		EXPECT_THAT(listener.events, IsEmpty());
		enumerator.change({ {}, before.recording, std::nullopt, L"m" });
		poll();
		EXPECT_THAT(listener.events, ElementsAre(L"removed s", L"playback none"));
	}

	TEST_F(SnapshotDeviceEnumeratorTest, ReportsNothingAfterUnregistering) {
		enumerator.change({ {}, {}, std::nullopt, std::nullopt });
		enumerator.unregisterDeviceEvents();
		EXPECT_FALSE(enumerator.subscribed);
		poll();
		EXPECT_THAT(listener.events, IsEmpty());
	}
}
