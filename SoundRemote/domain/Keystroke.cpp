#include "Keystroke.h"

#include <vector>

// layoutKeyName() depends on the platform and is in platform/.

namespace {
	// Virtual-key codes used by the network protocol, same values as the Win32 VK_* constants.
	namespace Vk {
		constexpr int pause = 0x13;
		constexpr int snapshot = 0x2C;
		constexpr int sleep = 0x5F;
		constexpr int browserBack = 0xA6;
		constexpr int browserForward = 0xA7;
		constexpr int browserRefresh = 0xA8;
		constexpr int browserStop = 0xA9;
		constexpr int browserSearch = 0xAA;
		constexpr int browserFavorites = 0xAB;
		constexpr int browserHome = 0xAC;
		constexpr int volumeMute = 0xAD;
		constexpr int volumeDown = 0xAE;
		constexpr int volumeUp = 0xAF;
		constexpr int mediaNextTrack = 0xB0;
		constexpr int mediaPrevTrack = 0xB1;
		constexpr int mediaStop = 0xB2;
		constexpr int mediaPlayPause = 0xB3;
		constexpr int launchMail = 0xB4;
		constexpr int launchMediaSelect = 0xB5;
		constexpr int launchApp1 = 0xB6;
		constexpr int launchApp2 = 0xB7;
	}
}

Keystroke::Keystroke(int key, int mods): key_(key) {
	if (mods == 0)
		return;
	if (mods & static_cast<int>(ModKey::Win))
		mods_.insert(ModKeyVk::Win);
	if (mods & static_cast<int>(ModKey::Ctrl))
		mods_.insert(ModKeyVk::Ctrl);
	if (mods & static_cast<int>(ModKey::Shift))
		mods_.insert(ModKeyVk::Shift);
	if (mods & static_cast<int>(ModKey::Alt))
		mods_.insert(ModKeyVk::Alt);
}

int Keystroke::key() const {
	return key_;
}

std::vector<int> Keystroke::modKeys() const {
	std::vector<int> result;
	for (const auto mod : { ModKeyVk::Win, ModKeyVk::Ctrl, ModKeyVk::Shift, ModKeyVk::Alt }) {
		if (mods_.contains(mod)) {
			result.push_back(static_cast<int>(mod));
		}
	}
	return result;
}

std::wstring Keystroke::toString() const {
	std::vector<std::wstring> keys;
	if (mods_.contains(ModKeyVk::Win)) {
		keys.emplace_back(L"Win");
	}
	if (mods_.contains(ModKeyVk::Ctrl)) {
		keys.emplace_back(L"Ctrl");
	}
	if (mods_.contains(ModKeyVk::Shift)) {
		keys.emplace_back(L"Shift");
	}
	if (mods_.contains(ModKeyVk::Alt)) {
		keys.emplace_back(L"Alt");
	}
	keys.emplace_back(getVkCodeDescription(key_));
	std::wstring result;
	for (auto&& keyString: keys) {
		if (!result.empty()) {
			result.append(L" + ");
		}
		result.append(keyString);
	}
	return result;
}

std::wstring Keystroke::getVkCodeDescription(int vkCode) const {
	switch (vkCode) {
	case Vk::browserBack:
		return L"Browser Back";
	case Vk::browserForward:
		return L"Browser Forward";
	case Vk::browserRefresh:
		return L"Browser Refresh";
	case Vk::browserStop:
		return L"Browser Stop";
	case Vk::browserSearch:
		return L"Browser Search";
	case Vk::browserFavorites:
		return L"Browser Favorites";
	case Vk::browserHome:
		return L"Browser Home";

	case Vk::volumeMute:
		return L"Mute";
	case Vk::volumeDown:
		return L"Volume Down";
	case Vk::volumeUp:
		return L"Volume Up";
	case Vk::mediaNextTrack:
		return L"Next Track";
	case Vk::mediaPrevTrack:
		return L"Previous Track";
	case Vk::mediaStop:
		return L"Stop Media";
	case Vk::mediaPlayPause:
		return L"Play/Pause Media";

	case Vk::launchMail:
		return L"Start Mail";
	case Vk::launchMediaSelect:
		return L"Select Media";
	case Vk::launchApp1:
		return L"Start Application 1";
	case Vk::launchApp2:
		return L"Start Application 2";

	case Vk::sleep:
		return L"Computer Sleep";

	case Vk::snapshot:
		return L"Print Screen";
	case Vk::pause:
		return L"Pause";

	default:
		break;
	}

	return layoutKeyName(vkCode);
}
