#include "pch.h"

#include <set>
#include <utility>

#include "platform/macos/MacKeyMap.h"

// The key map doesn't need macOS, so it is tested on Linux too
namespace {
	using MacKeyMap::KeyType;

	TEST(MacKeyMapTest, FindsSymbols) {
		const auto expect = [](int vkCode, char symbol, int code) {
			const auto key = MacKeyMap::find(vkCode);
			ASSERT_TRUE(key) << vkCode;
			EXPECT_EQ(key->symbol, symbol);
			EXPECT_EQ(key->code, code) << symbol;
		};
		// kVK_ANSI_* constants
		expect('A', 'a', 0x00);
		expect('V', 'v', 0x09);
		expect('B', 'b', 0x0B);
		expect('T', 't', 0x11);
		expect('1', '1', 0x12);
		expect('5', '5', 0x17);
		expect('0', '0', 0x1D);
		expect('P', 'p', 0x23);
		expect('M', 'm', 0x2E);
		expect(0xBA, ';', 0x29);
		expect(0xBB, '=', 0x18);
		expect(0xBC, ',', 0x2B);
		expect(0xBD, '-', 0x1B);
		expect(0xBE, '.', 0x2F);
		expect(0xBF, '/', 0x2C);
		expect(0xC0, '`', 0x32);
		expect(0xDB, '[', 0x21);
		expect(0xDC, '\\', 0x2A);
		expect(0xDD, ']', 0x1E);
		expect(0xDE, '\'', 0x27);
	}

	TEST(MacKeyMapTest, FindsOtherKeys) {
		EXPECT_EQ(MacKeyMap::find(0x0D)->code, 0x24);	// kVK_Return
		EXPECT_EQ(MacKeyMap::find(0x26)->code, 0x7E);	// kVK_UpArrow
		EXPECT_EQ(MacKeyMap::find(0x60)->code, 0x52);	// kVK_ANSI_Keypad0
		EXPECT_EQ(MacKeyMap::find(0x68)->code, 0x5B);	// kVK_ANSI_Keypad8
		EXPECT_EQ(MacKeyMap::find(0x70)->code, 0x7A);	// kVK_F1
		EXPECT_EQ(MacKeyMap::find(0x7B)->code, 0x6F);	// kVK_F12
		EXPECT_EQ(MacKeyMap::find(0x14)->type, KeyType::capsLock);
	}

	TEST(MacKeyMapTest, FindsMediaKeys) {
		for (const auto& [vkCode, keyType] : { std::pair{ 0xB3, 16 }, { 0xB0, 17 }, { 0xB1, 18 },
			{ 0xAF, 0 }, { 0xAE, 1 }, { 0xAD, 7 } }) {
			const auto key = MacKeyMap::find(vkCode);
			ASSERT_TRUE(key);
			EXPECT_EQ(key->type, KeyType::media);
			EXPECT_EQ(key->code, keyType);
		}
		EXPECT_FALSE(MacKeyMap::find(0xB2)) << "There is no Stop key on macOS";
	}

	TEST(MacKeyMapTest, FindsModifiers) {
		for (const int vkCode : { 0x10, 0x11, 0x12, 0x5B }) {
			EXPECT_TRUE(MacKeyMap::find(vkCode));
		}
		EXPECT_EQ(MacKeyMap::find(0x5B)->code, 0x37) << "Win is Command";
	}

	TEST(MacKeyMapTest, KeysAreDifferent) {
		std::set<std::pair<KeyType, int>> keys;
		// Modifiers outside of this range have several codes for one key
		for (int vkCode = 0x13; vkCode < 0xA0; ++vkCode) {
			const auto key = MacKeyMap::find(vkCode);
			// F13 to F15 are also used for Print Screen, Scroll Lock and Pause
			if (!key || (vkCode >= 0x7C && vkCode <= 0x7E)) { continue; }
			EXPECT_LT(key->code, 128);
			EXPECT_TRUE(keys.insert({ key->type, key->code }).second) << vkCode;
		}
	}
}
