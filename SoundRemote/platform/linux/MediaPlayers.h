#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

class SessionBus;

/// <summary>
/// Controls running media players, including browsers, through their MPRIS D-Bus interface.
/// </summary>
class MediaPlayers {
public:
	struct Player {
		/// D-Bus name
		std::string name;
		/// "Playing", "Paused" or "Stopped"
		std::string status;
	};
	/// Receives an empty string on success or the description of the problem.
	using ResultHandler = std::function<void(const std::string& error)>;

	explicit MediaPlayers(std::shared_ptr<SessionBus> bus);

	/// <summary>
	/// Sends a command to the player the user most likely means.
	/// </summary>
	/// <param name="command">Method of org.mpris.MediaPlayer2.Player without arguments</param>
	void send(const std::string& command, ResultHandler onResult);

	/// <summary>
	/// Selects the player to control: one that is playing, otherwise the one controlled last,
	/// otherwise a paused one.
	/// </summary>
	/// <returns>Name of the player or an empty string if there are none.</returns>
	static std::string choose(const std::vector<Player>& players, const std::string& lastUsed);

private:
	struct Query;
	void sendTo(const std::string& player, const std::string& command, ResultHandler onResult);

	const std::shared_ptr<SessionBus> bus_;
	/// D-Bus name of the player controlled last
	std::string lastUsed_;
};
