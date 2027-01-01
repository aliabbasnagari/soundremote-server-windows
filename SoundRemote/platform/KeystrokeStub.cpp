#include "domain/Keystroke.h"

#include <string>

// Used on the platforms that can't emulate keystrokes yet, see Phase 4 in PHASES.md.

void Keystroke::emulate() const {}

// Key names for the US layout
std::wstring Keystroke::layoutKeyName(int vkCode) {
	if ((vkCode >= '0' && vkCode <= '9') || (vkCode >= 'A' && vkCode <= 'Z')) {
		return { static_cast<wchar_t>(vkCode) };
	}
	if (vkCode >= 0x60 && vkCode <= 0x69) {
		return L"Num " + std::to_wstring(vkCode - 0x60);
	}
	if (vkCode >= 0x70 && vkCode <= 0x87) {
		return L"F" + std::to_wstring(vkCode - 0x70 + 1);
	}
	switch (vkCode) {
	case 0x08: return L"Backspace";
	case 0x09: return L"Tab";
	case 0x0D: return L"Enter";
	case 0x14: return L"Caps Lock";
	case 0x1B: return L"Esc";
	case 0x20: return L"Space";
	case 0x21: return L"Page Up";
	case 0x22: return L"Page Down";
	case 0x23: return L"End";
	case 0x24: return L"Home";
	case 0x25: return L"Left";
	case 0x26: return L"Up";
	case 0x27: return L"Right";
	case 0x28: return L"Down";
	case 0x2D: return L"Insert";
	case 0x2E: return L"Delete";
	case 0x5B: return L"Left Windows";
	case 0x5C: return L"Right Windows";
	case 0x5D: return L"Application";
	case 0x6A: return L"Num *";
	case 0x6B: return L"Num +";
	case 0x6D: return L"Num -";
	case 0x6E: return L"Num Del";
	case 0x6F: return L"Num /";
	case 0x90: return L"Num Lock";
	case 0x91: return L"Scroll Lock";
	case 0xBA: return L";";
	case 0xBB: return L"=";
	case 0xBC: return L",";
	case 0xBD: return L"-";
	case 0xBE: return L".";
	case 0xBF: return L"/";
	case 0xC0: return L"`";
	case 0xDB: return L"[";
	case 0xDC: return L"\\";
	case 0xDD: return L"]";
	case 0xDE: return L"'";
	default: return L"Unknown key";
	}
}
