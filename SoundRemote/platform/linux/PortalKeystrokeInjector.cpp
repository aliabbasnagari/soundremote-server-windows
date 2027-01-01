#include "PortalKeystrokeInjector.h"

#include <stdexcept>
#include <utility>

#include "common/Util.h"
#include "platform/linux/EiKeyboard.h"

namespace {
	// Enough to get a permission that was given before. If the user had to answer the dialog, the
	// shortcut is old by then and could hit the wrong window.
	constexpr auto maxWait = std::chrono::seconds(2);
	constexpr size_t maxWaiting = 32;
	constexpr auto connectTimeout = std::chrono::seconds(5);
}

PortalKeystrokeInjector::PortalKeystrokeInjector(boost::asio::io_context& ioContext,
	std::shared_ptr<SessionBus> bus, TokenStorage tokenStorage, Report report)
	: ioContext_(ioContext), tokenStorage_(std::move(tokenStorage)), report_(std::move(report)),
	portal_(std::move(bus)), connectTimer_(ioContext) {
	portal_.checkAvailable([this](const bool available) {
		// A keystroke can come before the answer, then the request shows if it works
		if (state_ != State::idle) { return; }
		if (available) {
			report_("The desktop will ask for permission when the first keyboard shortcut arrives. "
				"Media and volume keys don't need it.");
		} else {
			stop(State::disabled, "Only media and volume keys work: this desktop doesn't let apps "
				"press other keys.");
		}
	});
}

PortalKeystrokeInjector::~PortalKeystrokeInjector() = default;

bool PortalKeystrokeInjector::send(const Keystroke& keystroke) {
	switch (state_) {
	case State::ready:
		return keyboard_->send(keystroke);
	case State::idle:
		requestPermission();
		[[fallthrough]];
	case State::requesting:
		if (waiting_.size() >= maxWaiting) { return false; }
		waiting_.push_back({ keystroke, Clock::now() });
		return true;
	case State::disabled:
		break;
	}
	return false;
}

void PortalKeystrokeInjector::requestPermission() {
	state_ = State::requesting;
	report_("Requesting access to the keyboard. If the desktop asks for permission, allow it on "
		"this computer.");
	portal_.requestKeyboard(tokenStorage_.load(),
		[this](const RemoteDesktopPortal::Result& result) { onPermission(result); });
}

void PortalKeystrokeInjector::onPermission(const RemoteDesktopPortal::Result& result) {
	using enum RemoteDesktopPortal::Status;
	switch (result.status) {
	case granted:
		break;
	case denied:
		stop(State::disabled, "Access to the keyboard was denied, only media and volume keys work. "
			"Restart SoundRemote to be asked again.");
		return;
	case failed:
		stop(State::idle, "Couldn't get access to the keyboard: " + result.error + '.');
		return;
	}
	tokenStorage_.save(result.restoreToken);
	try {
		keyboard_ = std::make_unique<EiKeyboard>(ioContext_, result.eisSocket,
			[this]() { onReady(); },
			[this]() {
				stop(State::idle, "The desktop ended the access to the keyboard. It will be "
					"requested again for the next shortcut.");
			});
	} catch (const std::runtime_error& e) {
		stop(State::idle, std::string("Couldn't get access to the keyboard: ") + e.what() + '.');
		return;
	}
	connectTimer_.expires_after(connectTimeout);
	connectTimer_.async_wait([this](const boost::system::error_code& ec) {
		if (!ec && state_ == State::requesting) {
			stop(State::idle, "Couldn't get access to the keyboard: the desktop didn't provide one.");
		}
	});
}

void PortalKeystrokeInjector::onReady() {
	connectTimer_.cancel();
	state_ = State::ready;
	report_("Keyboard shortcuts are ready.");
	for (const auto& [keystroke, received] : std::exchange(waiting_, {})) {
		const auto name = Util::toUtf8(keystroke.toString());
		if (Clock::now() - received > maxWait) {
			report_(name + " was not pressed: it waited for the permission too long.");
		} else if (!keyboard_->send(keystroke)) {
			report_(name + " was not pressed: there is no such key.");
		}
	}
}

void PortalKeystrokeInjector::stop(const State state, const std::string& message) {
	connectTimer_.cancel();
	state_ = state;
	waiting_.clear();
	keyboard_.reset();
	portal_.close();
	report_(message);
}
