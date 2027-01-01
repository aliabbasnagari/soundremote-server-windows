#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

/// <summary>
/// Translation of the virtual-key codes used by the network protocol to macOS keys. Doesn't need
/// the macOS headers. Key codes are the <c>kVK_*</c> constants of Carbon.
/// </summary>
namespace MacKeyMap {
	enum class KeyType {
		/// A usual key, pressed by its key code.
		normal,
		/// A media or volume key. The code is an <c>NX_KEYTYPE_*</c> constant.
		media,
		/// Caps Lock. Pressing its key from a program doesn't switch it.
		capsLock
	};

	struct Key {
		/// For a key with a symbol, the key at this place on a US keyboard.
		uint16_t code = 0;
		/// Symbol to look for in the current keyboard layout, 0 if the key is the same in all.
		char symbol = 0;
		KeyType type = KeyType::normal;
	};

	/// Symbols of a US keyboard, the position is the key code. '\n' is for the other keys.
	inline constexpr std::string_view usSymbols =
		"asdfhgzxcv\nbqweryt123465=97-80]ou[ip\nlj'k;\\,/nm.\n\n`";

	/// <summary>
	/// Finds the macOS key for a virtual-key code.
	/// </summary>
	/// <returns>The key or an empty <c>optional</c> if there is no equivalent.</returns>
	inline std::optional<Key> find(int vkCode) {
		const auto key = [](int code) { return Key{ static_cast<uint16_t>(code) }; };
		const auto mediaKey = [](int code) {
			return Key{ static_cast<uint16_t>(code), 0, KeyType::media };
		};
		const auto symbolKey = [](char symbol) {
			return Key{ static_cast<uint16_t>(usSymbols.find(symbol)), symbol };
		};

		if (vkCode >= '0' && vkCode <= '9') { return symbolKey(static_cast<char>(vkCode)); }
		if (vkCode >= 'A' && vkCode <= 'Z') {
			return symbolKey(static_cast<char>(vkCode - 'A' + 'a'));
		}
		if (vkCode >= 0x60 && vkCode <= 0x69) {
			constexpr int codes[] = { 82, 83, 84, 85, 86, 87, 88, 89, 91, 92 };
			return key(codes[vkCode - 0x60]);
		}
		// F1 to F20, there are no more on macOS
		if (vkCode >= 0x70 && vkCode <= 0x83) {
			constexpr int codes[] = { 122, 120, 99, 118, 96, 97, 98, 100, 101, 109, 103, 111,
				105, 107, 113, 106, 64, 79, 80, 90 };
			return key(codes[vkCode - 0x70]);
		}

		switch (vkCode) {
		// Typing
		case 0xBA: return symbolKey(';');
		case 0xBB: return symbolKey('=');
		case 0xBC: return symbolKey(',');
		case 0xBD: return symbolKey('-');
		case 0xBE: return symbolKey('.');
		case 0xBF: return symbolKey('/');
		case 0xC0: return symbolKey('`');
		case 0xDB: return symbolKey('[');
		case 0xDC: return symbolKey('\\');
		case 0xDD: return symbolKey(']');
		case 0xDE: return symbolKey('\'');
		// Control
		case 0x08: return key(51);
		case 0x09: return key(48);
		case 0x0D: return key(36);
		case 0x14: return Key{ 57, 0, KeyType::capsLock };
		case 0x1B: return key(53);
		case 0x20: return key(49);
		case 0x5D: return key(110);
		// Mac keyboards have F13, F14 and F15 in place of Print Screen, Scroll Lock and Pause
		case 0x2C: return key(105);
		case 0x91: return key(107);
		case 0x13: return key(113);
		// Navigation
		case 0x21: return key(116);
		case 0x22: return key(121);
		case 0x23: return key(119);
		case 0x24: return key(115);
		case 0x25: return key(123);
		case 0x26: return key(126);
		case 0x27: return key(124);
		case 0x28: return key(125);
		case 0x2D: return key(114);	// Help is in place of Insert
		case 0x2E: return key(117);
		// Numpad
		case 0x6A: return key(67);
		case 0x6B: return key(69);
		case 0x6D: return key(78);
		case 0x6E: return key(65);
		case 0x6F: return key(75);
		case 0x90: return key(71);	// Clear is in place of Num Lock
		// Modifiers
		case 0x10: case 0xA0: return key(56);
		case 0xA1: return key(60);
		case 0x11: case 0xA2: return key(59);
		case 0xA3: return key(62);
		case 0x12: case 0xA4: return key(58);
		case 0xA5: return key(61);
		case 0x5B: return key(55);
		case 0x5C: return key(54);
		// Media. There is no key that stops playback.
		case 0xAD: return mediaKey(7);
		case 0xAE: return mediaKey(1);
		case 0xAF: return mediaKey(0);
		case 0xB0: return mediaKey(17);
		case 0xB1: return mediaKey(18);
		case 0xB3: return mediaKey(16);
		default: return std::nullopt;
		}
	}
}
