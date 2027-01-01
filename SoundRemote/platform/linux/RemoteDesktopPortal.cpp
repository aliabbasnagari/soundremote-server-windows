#include "RemoteDesktopPortal.h"

#include <algorithm>
#include <cstdint>
#include <random>
#include <utility>

#include "platform/linux/SessionBus.h"

namespace {
	constexpr auto service = "org.freedesktop.portal.Desktop";
	constexpr auto path = "/org/freedesktop/portal/desktop";
	constexpr auto remoteDesktop = "org.freedesktop.portal.RemoteDesktop";
	constexpr auto requestInterface = "org.freedesktop.portal.Request";
	constexpr auto responseSignal = "Response";

	constexpr uint32_t keyboardDevice = 1;
	constexpr uint32_t persistUntilRevoked = 2;
	// The first version with ConnectToEIS and restore tokens
	constexpr uint32_t minVersion = 2;
}

RemoteDesktopPortal::RemoteDesktopPortal(std::shared_ptr<SessionBus> bus) : bus_(std::move(bus)) {
}

void RemoteDesktopPortal::checkAvailable(std::function<void(bool)> onResult) {
	auto message = SessionBus::newCall(service, path, DBUS_INTERFACE_PROPERTIES, "GetAll");
	DBusMessageIter arguments;
	dbus_message_iter_init_append(message.get(), &arguments);
	DBusArgs::addString(arguments, remoteDesktop);
	bus_->call(std::move(message), [onResult = std::move(onResult)](DBusMessage* reply,
		const std::string&) {
		DBusMessageIter properties;
		if (!reply || !dbus_message_iter_init(reply, &properties)) {
			onResult(false);
			return;
		}
		const auto number = [&](const char* name) -> uint32_t {
			const auto value = DBusArgs::find(properties, name);
			return value ? DBusArgs::toUint32(*value).value_or(0) : 0;
		};
		onResult(number("version") >= minVersion
			&& (number("AvailableDeviceTypes") & keyboardDevice) != 0);
	});
}

void RemoteDesktopPortal::requestKeyboard(const std::string& restoreToken,
	ResultHandler onResult) {
	onResult_ = std::move(onResult);
	request("CreateSession", [this](DBusMessageIter& arguments, const std::string& handleToken) {
		DBusArgs::Options(arguments).add("handle_token", handleToken)
			.add("session_handle_token", newToken());
	}, [this, restoreToken](DBusMessageIter& results) {
		const auto handle = DBusArgs::find(results, "session_handle");
		session_ = handle ? DBusArgs::toString(*handle).value_or("") : "";
		if (!dbus_validate_path(session_.c_str(), nullptr)) {
			session_.clear();
			fail("the desktop didn't create a session");
			return;
		}
		selectDevices(restoreToken);
	});
}

void RemoteDesktopPortal::close() {
	if (session_.empty()) { return; }
	bus_->call(SessionBus::newCall(service, session_, "org.freedesktop.portal.Session", "Close"),
		[](DBusMessage*, const std::string&) {});
	session_.clear();
}

void RemoteDesktopPortal::selectDevices(const std::string& restoreToken) {
	request("SelectDevices", [&](DBusMessageIter& arguments, const std::string& handleToken) {
		DBusArgs::addObjectPath(arguments, session_);
		DBusArgs::Options options(arguments);
		options.add("handle_token", handleToken).add("types", keyboardDevice)
			.add("persist_mode", persistUntilRevoked);
		if (!restoreToken.empty()) { options.add("restore_token", restoreToken); }
	}, [this](DBusMessageIter&) { start(); });
}

void RemoteDesktopPortal::start() {
	request("Start", [this](DBusMessageIter& arguments, const std::string& handleToken) {
		DBusArgs::addObjectPath(arguments, session_);
		DBusArgs::addString(arguments, "");	// No parent window
		DBusArgs::Options(arguments).add("handle_token", handleToken);
	}, [this](DBusMessageIter& results) {
		const auto devices = DBusArgs::find(results, "devices");
		if (!devices || (DBusArgs::toUint32(*devices).value_or(0) & keyboardDevice) == 0) {
			finish({ Status::denied, -1, {}, {} });
			return;
		}
		const auto token = DBusArgs::find(results, "restore_token");
		connectToEis(token ? DBusArgs::toString(*token).value_or("") : "");
	});
}

void RemoteDesktopPortal::connectToEis(const std::string& newRestoreToken) {
	auto message = SessionBus::newCall(service, path, remoteDesktop, "ConnectToEIS");
	DBusMessageIter arguments;
	dbus_message_iter_init_append(message.get(), &arguments);
	DBusArgs::addObjectPath(arguments, session_);
	{ const DBusArgs::Options noOptions(arguments); }
	bus_->call(std::move(message), [this, newRestoreToken](DBusMessage* reply,
		const std::string& error) {
		int socket = -1;
		if (!reply || !dbus_message_get_args(reply, nullptr, DBUS_TYPE_UNIX_FD, &socket,
			DBUS_TYPE_INVALID)) {
			fail(error.empty() ? "the desktop didn't open an input connection" : error);
			return;
		}
		finish({ Status::granted, socket, newRestoreToken, {} });
	});
}

void RemoteDesktopPortal::request(const std::string& method, const AddArguments& addArguments,
	ResponseHandler onResponse) {
	const auto handleToken = newToken();
	// The signal can arrive before the reply, so its object path has to be known in advance
	auto sender = bus_->uniqueName().substr(1);
	std::replace(sender.begin(), sender.end(), '.', '_');
	const auto requestPath = std::string(path) + "/request/" + sender + '/' + handleToken;
	bus_->onNextSignal(requestPath, requestInterface, responseSignal,
		[this, onResponse = std::move(onResponse)](DBusMessage* signal) {
			DBusMessageIter arguments;
			if (!dbus_message_iter_init(signal, &arguments)) {
				fail("invalid response of the desktop");
				return;
			}
			const auto code = DBusArgs::toUint32(arguments);
			dbus_message_iter_next(&arguments);
			if (code == 0u) {
				onResponse(arguments);
			} else if (code == 1u) {
				finish({ Status::denied, -1, {}, {} });
			} else {
				fail("the desktop ended the request");
			}
		});

	auto message = SessionBus::newCall(service, path, remoteDesktop, method);
	DBusMessageIter arguments;
	dbus_message_iter_init_append(message.get(), &arguments);
	addArguments(arguments, handleToken);
	bus_->call(std::move(message), [this, requestPath](DBusMessage* reply,
		const std::string& error) {
		if (reply) { return; }	// The result comes with the signal
		bus_->cancelSignal(requestPath, requestInterface, responseSignal);
		fail(error);
	});
}

void RemoteDesktopPortal::finish(const Result& result) {
	if (result.status != Status::granted) { close(); }
	if (const auto handler = std::exchange(onResult_, nullptr)) { handler(result); }
}

void RemoteDesktopPortal::fail(const std::string& error) {
	finish({ Status::failed, -1, {}, error });
}

std::string RemoteDesktopPortal::newToken() {
	// Session names should not be guessable
	std::random_device random;
	return "soundremote" + std::to_string(++tokenCount_) + '_' + std::to_string(random())
		+ std::to_string(random());
}
