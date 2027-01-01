#include "domain/Keystroke.h"

#include <Windows.h>

#include <string>
#include <vector>

void Keystroke::emulate() const {
	const auto keyCount = mods_.size() + 1;
	const auto inputLen = keyCount * 2;
	std::vector<INPUT> inputs{ inputLen };

	// All inputs
	for (auto i = 0; i < inputLen; ++i) {
		inputs[i].type = INPUT_KEYBOARD;
	}
	// Second half of the inputs is KEYUP
	for (auto i = keyCount; i < inputLen; ++i) {
		inputs[i].ki.dwFlags = KEYEVENTF_KEYUP;
	}

	// Set all but the middle pair of inputs to mods
	int index = 0;
	for (ModKeyVk modKey : mods_) {
		inputs[index].ki.wVk = static_cast<int>(modKey);
		inputs[inputLen - 1 - index].ki.wVk = static_cast<int>(modKey);
		++index;
	}
	
	// Set the pair of inputs in the middle to the main key
	inputs[inputLen / 2 - 1].ki.wVk = key_;
	inputs[inputLen / 2 - 1].ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
	inputs[inputLen / 2].ki.wVk = key_;
	inputs[inputLen / 2].ki.dwFlags = KEYEVENTF_KEYUP | KEYEVENTF_EXTENDEDKEY;

	const int eventsInserted = SendInput(static_cast<UINT>(inputLen), inputs.data(), sizeof(INPUT));
	if (eventsInserted != inputLen) {
		//TODO: handle SendInput error
	}
}

std::wstring Keystroke::layoutKeyName(int vkCode) {
	UINT scanCode = MapVirtualKeyW(vkCode, MAPVK_VK_TO_VSC);
	// Handle extended keys
	// https://learn.microsoft.com/en-us/windows/win32/inputdev/about-keyboard-input#extended-key-flag
	switch (vkCode) {
	case VK_RCONTROL: case VK_RMENU:
	case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
	case VK_LEFT: case VK_UP: case VK_RIGHT: case VK_DOWN:
	case VK_NUMLOCK: case VK_CANCEL: case VK_DIVIDE:
	case VK_LWIN: case VK_RWIN: case VK_APPS:
		scanCode |= KF_EXTENDED;
		break;
	}

	const auto descSize = 512;
	WCHAR desc[descSize];
	int result = GetKeyNameTextW(scanCode << 16, desc, descSize);
	if (result == 0) {
		return L"Unknown key";
	}
	return { desc, static_cast<size_t>(result) };
}
