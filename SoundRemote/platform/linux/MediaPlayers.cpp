#include "MediaPlayers.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include "platform/linux/SessionBus.h"

namespace {
	constexpr auto namePrefix = "org.mpris.MediaPlayer2.";
	constexpr auto playerPath = "/org/mpris/MediaPlayer2";
	constexpr auto playerInterface = "org.mpris.MediaPlayer2.Player";
	// A player that hangs must not delay the command for the others
	constexpr auto statusTimeout = std::chrono::milliseconds(500);

	std::vector<std::string> playerNames(DBusMessage* listNamesReply) {
		std::vector<std::string> result;
		DBusMessageIter arguments;
		if (!dbus_message_iter_init(listNamesReply, &arguments)
			|| dbus_message_iter_get_arg_type(&arguments) != DBUS_TYPE_ARRAY) {
			return result;
		}
		DBusMessageIter name;
		dbus_message_iter_recurse(&arguments, &name);
		for (; dbus_message_iter_get_arg_type(&name) != DBUS_TYPE_INVALID;
			dbus_message_iter_next(&name)) {
			const auto text = DBusArgs::toString(name);
			if (text && text->starts_with(namePrefix)) { result.push_back(*text); }
		}
		return result;
	}
}

MediaPlayers::MediaPlayers(std::shared_ptr<SessionBus> bus) : bus_(std::move(bus)) {
}

struct MediaPlayers::Query {
	std::vector<Player> players;
	size_t remaining = 0;
};

void MediaPlayers::send(const std::string& command, ResultHandler onResult) {
	auto listNames = SessionBus::newCall(DBUS_SERVICE_DBUS, DBUS_PATH_DBUS, DBUS_INTERFACE_DBUS,
		"ListNames");
	bus_->call(std::move(listNames), [this, command, onResult = std::move(onResult)](
		DBusMessage* reply, const std::string& error) {
		if (!reply) {
			onResult(error);
			return;
		}
		const auto names = playerNames(reply);
		if (names.empty()) {
			onResult("no media player is running");
			return;
		}
		const auto query = std::make_shared<Query>();
		query->remaining = names.size();
		for (const auto& name : names) {
			bus_->call(
				SessionBus::newPropertyGet(name, playerPath, playerInterface, "PlaybackStatus"),
				[this, name, command, onResult, query](DBusMessage* status, const std::string&) {
					DBusMessageIter value;
					if (status && dbus_message_iter_init(status, &value)) {
						query->players.push_back({ name, DBusArgs::toString(value).value_or("") });
					}
					if (--query->remaining > 0) { return; }
					const auto player = choose(query->players, lastUsed_);
					if (player.empty()) {
						onResult("the media player doesn't respond");
					} else {
						sendTo(player, command, onResult);
					}
				}, statusTimeout);
		}
	});
}

std::string MediaPlayers::choose(const std::vector<Player>& players, const std::string& lastUsed) {
	if (players.empty()) { return {}; }
	const auto score = [&](const Player& player) {
		return (player.status == "Playing" ? 4 : 0) + (player.name == lastUsed ? 2 : 0)
			+ (player.status == "Paused" ? 1 : 0);
	};
	return std::max_element(players.begin(), players.end(),
		[&](const Player& a, const Player& b) { return score(a) < score(b); })->name;
}

void MediaPlayers::sendTo(const std::string& player, const std::string& command,
	ResultHandler onResult) {
	lastUsed_ = player;
	bus_->call(SessionBus::newCall(player, playerPath, playerInterface, command),
		[onResult = std::move(onResult)](DBusMessage*, const std::string& error) {
			onResult(error);
		});
}
