#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/asio/steady_timer.hpp>

#include "domain/Keystroke.h"
#include "platform/linux/RemoteDesktopPortal.h"
#include "portable/IKeystrokeInjector.h"

class EiKeyboard;
class SessionBus;

/// <summary>
/// Presses keys in a Wayland session. Asks the desktop for permission when the first keystroke
/// arrives: users who don't need shortcuts never see the dialog, and desktops show an indicator
/// for as long as an app has the permission.
/// </summary>
class PortalKeystrokeInjector final : public IKeystrokeInjector {
public:
	using Report = std::function<void(const std::string& message)>;
	/// Storage of the token that lets the desktop skip the dialog the next time.
	struct TokenStorage {
		std::function<std::string()> load;
		std::function<void(const std::string& token)> save;
	};

	PortalKeystrokeInjector(boost::asio::io_context& ioContext, std::shared_ptr<SessionBus> bus,
		TokenStorage tokenStorage, Report report);
	~PortalKeystrokeInjector() override;

	/// <returns>
	/// True also if the keystroke waits for the permission. Problems are reported later then.
	/// </returns>
	bool send(const Keystroke& keystroke) override;

private:
	using Clock = std::chrono::steady_clock;
	enum class State {
		/// The permission is not requested yet, or was lost
		idle,
		requesting,
		ready,
		/// Keystrokes won't work until restart
		disabled
	};
	struct Waiting {
		Keystroke keystroke;
		Clock::time_point received;
	};

	void requestPermission();
	void onPermission(const RemoteDesktopPortal::Result& result);
	void onReady();
	void stop(State state, const std::string& message);

	boost::asio::io_context& ioContext_;
	const TokenStorage tokenStorage_;
	const Report report_;
	RemoteDesktopPortal portal_;
	std::unique_ptr<EiKeyboard> keyboard_;
	boost::asio::steady_timer connectTimer_;
	State state_ = State::idle;
	std::vector<Waiting> waiting_;
};
