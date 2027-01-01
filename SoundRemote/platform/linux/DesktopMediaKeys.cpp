#include "DesktopMediaKeys.h"

#include <utility>

#include "common/Util.h"
#include "domain/Keystroke.h"
#include "platform/linux/MediaPlayers.h"
#include "platform/linux/PulseVolume.h"

DesktopMediaKeys::DesktopMediaKeys(std::unique_ptr<PulseVolume> volume,
	std::unique_ptr<MediaPlayers> players, std::unique_ptr<IKeystrokeInjector> otherKeys,
	Report report)
	: volume_(std::move(volume)), players_(std::move(players)), otherKeys_(std::move(otherKeys)),
	report_(std::move(report)) {
}

DesktopMediaKeys::~DesktopMediaKeys() = default;

bool DesktopMediaKeys::send(const Keystroke& keystroke) {
	// With modifiers these are ordinary shortcuts
	if (keystroke.modKeys().empty()) {
		switch (keystroke.key()) {
		case 0xAD: return volume_ && volume_->toggleMute();
		case 0xAE: return volume_ && volume_->lower();
		case 0xAF: return volume_ && volume_->raise();
		default: break;
		}
		if (const char* command = playerCommand(keystroke.key())) {
			if (!players_) { return false; }
			players_->send(command, [report = report_, name = Util::toUtf8(keystroke.toString())](
				const std::string& error) {
				if (!error.empty()) { report(name + " had no effect: " + error + '.'); }
			});
			return true;
		}
	}
	return otherKeys_ && otherKeys_->send(keystroke);
}

const char* DesktopMediaKeys::playerCommand(const int vkCode) {
	switch (vkCode) {
	case 0xB0: return "Next";
	case 0xB1: return "Previous";
	case 0xB2: return "Stop";
	case 0xB3: return "PlayPause";
	default: return nullptr;
	}
}
