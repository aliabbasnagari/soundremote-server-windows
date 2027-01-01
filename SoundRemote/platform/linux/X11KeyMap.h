#pragma once

#include <optional>
#include <string_view>

#include <X11/X.h>
#include <X11/XF86keysym.h>
#include <X11/keysym.h>

/// <summary>
/// Translation of the virtual-key codes used by the network protocol to X11 keys.
/// </summary>
namespace X11KeyMap {
	struct Key {
		KeySym keysym = NoSymbol;
		/// X11 keycode of the key at this place on a US keyboard, for layouts that don't have the
		/// symbol. 0 for the keys every layout has.
		unsigned int usKeycode = 0;
		/// The key only produces the symbol when Num Lock is on.
		bool needsNumLock = false;
	};

	/// <summary>
	/// Finds the X11 key for a virtual-key code.
	/// </summary>
	/// <returns>The key or an empty <c>optional</c> if there is no equivalent.</returns>
	inline std::optional<Key> find(int vkCode) {
		// Keycode of the first key in each row of a US keyboard. Keys in a row are consecutive.
		struct Row {
			unsigned int firstKeycode;
			std::string_view symbols;
		};
		constexpr Row rows[] = {
			{ 10, "1234567890-=" }, { 24, "qwertyuiop[]" }, { 38, "asdfghjkl;'`" },
			{ 51, "\\zxcvbnm,./" }
		};
		// Keysyms of these symbols are the same as their ASCII codes
		const auto symbolKey = [&](char symbol) -> std::optional<Key> {
			for (const auto& row : rows) {
				const auto position = row.symbols.find(symbol);
				if (position != std::string_view::npos) {
					return Key{ static_cast<KeySym>(symbol),
						row.firstKeycode + static_cast<unsigned int>(position) };
				}
			}
			return std::nullopt;
		};

		if (vkCode >= '0' && vkCode <= '9') { return symbolKey(static_cast<char>(vkCode)); }
		if (vkCode >= 'A' && vkCode <= 'Z') {
			return symbolKey(static_cast<char>(vkCode - 'A' + 'a'));
		}
		if (vkCode >= 0x60 && vkCode <= 0x69) {
			constexpr unsigned int keycodes[] = { 90, 87, 88, 89, 83, 84, 85, 79, 80, 81 };
			const int digit = vkCode - 0x60;
			return Key{ static_cast<KeySym>(XK_KP_0 + digit), keycodes[digit], true };
		}
		if (vkCode >= 0x70 && vkCode <= 0x87) {
			return Key{ static_cast<KeySym>(XK_F1 + (vkCode - 0x70)) };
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
		case 0x08: return Key{ XK_BackSpace };
		case 0x09: return Key{ XK_Tab };
		case 0x0D: return Key{ XK_Return };
		case 0x13: return Key{ XK_Pause };
		case 0x14: return Key{ XK_Caps_Lock };
		case 0x1B: return Key{ XK_Escape };
		case 0x20: return Key{ XK_space };
		case 0x2C: return Key{ XK_Print };
		case 0x5D: return Key{ XK_Menu };
		case 0x5F: return Key{ XF86XK_Sleep };
		case 0x91: return Key{ XK_Scroll_Lock };
		// Navigation
		case 0x21: return Key{ XK_Prior };
		case 0x22: return Key{ XK_Next };
		case 0x23: return Key{ XK_End };
		case 0x24: return Key{ XK_Home };
		case 0x25: return Key{ XK_Left };
		case 0x26: return Key{ XK_Up };
		case 0x27: return Key{ XK_Right };
		case 0x28: return Key{ XK_Down };
		case 0x2D: return Key{ XK_Insert };
		case 0x2E: return Key{ XK_Delete };
		// Numpad
		case 0x6A: return Key{ XK_KP_Multiply };
		case 0x6B: return Key{ XK_KP_Add };
		case 0x6D: return Key{ XK_KP_Subtract };
		case 0x6E: return Key{ XK_KP_Decimal, 91, true };
		case 0x6F: return Key{ XK_KP_Divide };
		case 0x90: return Key{ XK_Num_Lock };
		// Modifiers
		case 0x10: case 0xA0: return Key{ XK_Shift_L };
		case 0xA1: return Key{ XK_Shift_R };
		case 0x11: case 0xA2: return Key{ XK_Control_L };
		case 0xA3: return Key{ XK_Control_R };
		case 0x12: case 0xA4: return Key{ XK_Alt_L };
		case 0xA5: return Key{ XK_Alt_R };
		case 0x5B: return Key{ XK_Super_L };
		case 0x5C: return Key{ XK_Super_R };
		// Browser
		case 0xA6: return Key{ XF86XK_Back };
		case 0xA7: return Key{ XF86XK_Forward };
		case 0xA8: return Key{ XF86XK_Refresh };
		case 0xA9: return Key{ XF86XK_Stop };
		case 0xAA: return Key{ XF86XK_Search };
		case 0xAB: return Key{ XF86XK_Favorites };
		case 0xAC: return Key{ XF86XK_HomePage };
		// Media
		case 0xAD: return Key{ XF86XK_AudioMute };
		case 0xAE: return Key{ XF86XK_AudioLowerVolume };
		case 0xAF: return Key{ XF86XK_AudioRaiseVolume };
		case 0xB0: return Key{ XF86XK_AudioNext };
		case 0xB1: return Key{ XF86XK_AudioPrev };
		case 0xB2: return Key{ XF86XK_AudioStop };
		case 0xB3: return Key{ XF86XK_AudioPlay };
		// Applications
		case 0xB4: return Key{ XF86XK_Mail };
		case 0xB5: return Key{ XF86XK_AudioMedia };
		case 0xB6: return Key{ XF86XK_MyComputer };
		case 0xB7: return Key{ XF86XK_Calculator };
		default: return std::nullopt;
		}
	}
}
