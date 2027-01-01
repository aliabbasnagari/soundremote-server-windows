#include "pch.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "domain/Keystroke.h"
#include "platform/linux/DesktopMediaKeys.h"
#include "platform/linux/MediaPlayers.h"
#include "platform/linux/PulseVolume.h"

namespace {
	constexpr int CTRL = (1 << 1);

	class FakeInjector final : public IKeystrokeInjector {
	public:
		explicit FakeInjector(std::vector<int>& keys) : keys_(keys) {}
		bool send(const Keystroke& keystroke) override {
			keys_.push_back(keystroke.key());
			return true;
		}
	private:
		std::vector<int>& keys_;
	};

	TEST(DesktopMediaKeysTest, PassesOnOnlyOtherKeystrokes) {
		std::vector<int> keys;
		DesktopMediaKeys mediaKeys(nullptr, nullptr, std::make_unique<FakeInjector>(keys),
			[](const std::string&) {});

		EXPECT_TRUE(mediaKeys.send(Keystroke('W', CTRL)));
		EXPECT_TRUE(mediaKeys.send(Keystroke(0xAF, CTRL)));
		// Without modifiers they are not pressed, and here is nothing to handle them
		EXPECT_FALSE(mediaKeys.send(Keystroke(0xAF, 0)));
		EXPECT_FALSE(mediaKeys.send(Keystroke(0xB3, 0)));

		EXPECT_EQ(keys, (std::vector<int>{ 'W', 0xAF }));
	}

	TEST(DesktopMediaKeysTest, NothingForOtherKeys) {
		DesktopMediaKeys mediaKeys(nullptr, nullptr, nullptr, [](const std::string&) {});

		EXPECT_FALSE(mediaKeys.send(Keystroke('W', CTRL)));
	}

	TEST(DesktopMediaKeysTest, PlayerCommands) {
		EXPECT_STREQ(DesktopMediaKeys::playerCommand(0xB3), "PlayPause");
		EXPECT_STREQ(DesktopMediaKeys::playerCommand(0xB0), "Next");
		EXPECT_STREQ(DesktopMediaKeys::playerCommand(0xB1), "Previous");
		EXPECT_STREQ(DesktopMediaKeys::playerCommand(0xB2), "Stop");
		EXPECT_EQ(DesktopMediaKeys::playerCommand('W'), nullptr);
	}

	TEST(MediaPlayersTest, ChoosesPlayer) {
		const MediaPlayers::Player stopped{ "a", "Stopped" };
		const MediaPlayers::Player paused{ "b", "Paused" };
		const MediaPlayers::Player playing{ "c", "Playing" };

		EXPECT_EQ(MediaPlayers::choose({}, "a"), "");
		EXPECT_EQ(MediaPlayers::choose({ stopped }, ""), "a");
		EXPECT_EQ(MediaPlayers::choose({ stopped, paused }, ""), "b");
		EXPECT_EQ(MediaPlayers::choose({ stopped, paused }, "a"), "a");
		EXPECT_EQ(MediaPlayers::choose({ stopped, paused, playing }, "a"), "c");
	}
}
