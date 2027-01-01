#include "SessionBus.h"

#include <new>
#include <stdexcept>
#include <vector>

#include <unistd.h>

#include <boost/asio/post.hpp>

namespace {
	std::string matchRule(const std::string& path, const std::string& interface,
		const std::string& member) {
		return "type='signal',path='" + path + "',interface='" + interface + "',member='" + member
			+ "'";
	}

	SessionBus::MessagePtr checked(DBusMessage* message) {
		if (!message) { throw std::bad_alloc(); }
		return SessionBus::MessagePtr(message);
	}

	void check(dbus_bool_t allocated) {
		if (!allocated) { throw std::bad_alloc(); }
	}
}

void SessionBus::ConnectionCloser::operator()(DBusConnection* connection) const {
	dbus_connection_close(connection);
	dbus_connection_unref(connection);
}

SessionBus::SessionBus(boost::asio::io_context& ioContext)
	: ioContext_(ioContext), socket_(ioContext) {
	DBusError error;
	dbus_error_init(&error);
	connection_.reset(dbus_bus_get_private(DBUS_BUS_SESSION, &error));
	if (!connection_) {
		const std::string message = error.message ? error.message : "unknown error";
		dbus_error_free(&error);
		throw std::runtime_error("Couldn't connect to the session bus: " + message);
	}
	dbus_connection_set_exit_on_disconnect(connection_.get(), FALSE);
	check(dbus_connection_add_filter(connection_.get(),
		[](DBusConnection*, DBusMessage* message, void* userData) {
			static_cast<SessionBus*>(userData)->onMessage(message);
			return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
		}, this, nullptr));

	int fd = -1;
	if (!dbus_connection_get_unix_fd(connection_.get(), &fd)) {
		throw std::runtime_error("The session bus connection has no socket");
	}
	// A duplicate, because both libdbus and the descriptor close theirs
	fd = dup(fd);
	if (fd < 0) { throw std::runtime_error("Couldn't duplicate the session bus socket"); }
	socket_.assign(fd);
	waitForData();
}

SessionBus::~SessionBus() {
	*alive_ = false;
}

SessionBus::MessagePtr SessionBus::newCall(const std::string& service, const std::string& path,
	const std::string& interface, const std::string& method) {
	return checked(dbus_message_new_method_call(service.c_str(), path.c_str(), interface.c_str(),
		method.c_str()));
}

SessionBus::MessagePtr SessionBus::newPropertyGet(const std::string& service,
	const std::string& path, const std::string& interface, const std::string& property) {
	auto message = newCall(service, path, DBUS_INTERFACE_PROPERTIES, "Get");
	DBusMessageIter arguments;
	dbus_message_iter_init_append(message.get(), &arguments);
	DBusArgs::addString(arguments, interface);
	DBusArgs::addString(arguments, property);
	return message;
}

void SessionBus::call(MessagePtr message, ReplyHandler handler,
	const std::chrono::milliseconds timeout) {
	uint32_t serial = 0;
	if (!dbus_connection_get_is_connected(connection_.get())
		|| !dbus_connection_send(connection_.get(), message.get(), &serial)) {
		schedule([handler = std::move(handler)]() {
			handler(nullptr, "no connection to the session bus");
		});
		return;
	}
	auto timer = std::make_unique<boost::asio::steady_timer>(ioContext_, timeout);
	timer->async_wait([this, alive = alive_, serial](const boost::system::error_code& ec) {
		if (!ec && *alive) { finishCall(serial, nullptr, "no reply"); }
	});
	calls_[serial] = { std::move(handler), std::move(timer) };
	// Sending can also read messages, which then don't make the socket readable anymore
	schedule([this]() { processMessages(); });
}

void SessionBus::onNextSignal(const std::string& path, const std::string& interface,
	const std::string& member, SignalHandler handler) {
	const auto rule = matchRule(path, interface, member);
	if (signals_.insert_or_assign(rule, std::move(handler)).second) {
		// Without an error argument it doesn't wait for the reply
		dbus_bus_add_match(connection_.get(), rule.c_str(), nullptr);
	}
}

void SessionBus::cancelSignal(const std::string& path, const std::string& interface,
	const std::string& member) {
	const auto rule = matchRule(path, interface, member);
	if (signals_.erase(rule) > 0) {
		dbus_bus_remove_match(connection_.get(), rule.c_str(), nullptr);
	}
}

std::string SessionBus::uniqueName() const {
	const char* name = dbus_bus_get_unique_name(connection_.get());
	return name ? name : "";
}

void SessionBus::waitForData() {
	socket_.async_wait(boost::asio::posix::stream_descriptor::wait_read,
		[this, alive = alive_](const boost::system::error_code& ec) {
			if (ec || !*alive) { return; }
			processMessages();
			if (*alive && dbus_connection_get_is_connected(connection_.get())) { waitForData(); }
		});
}

void SessionBus::processMessages() {
	const auto alive = alive_;
	dbus_connection_read_write(connection_.get(), 0);
	while (*alive
		&& dbus_connection_dispatch(connection_.get()) == DBUS_DISPATCH_DATA_REMAINS) {}
	if (!*alive || dbus_connection_get_is_connected(connection_.get())) { return; }
	// Nobody is going to reply anymore
	std::vector<uint32_t> serials;
	for (const auto& [serial, call] : calls_) { serials.push_back(serial); }
	for (const auto serial : serials) {
		if (!*alive) { return; }
		finishCall(serial, nullptr, "lost connection to the session bus");
	}
}

void SessionBus::schedule(std::function<void()> action) {
	boost::asio::post(ioContext_, [alive = alive_, action = std::move(action)]() {
		if (*alive) { action(); }
	});
}

// Handlers are scheduled instead of being called here, so that they can do anything, even destroy
// this object, without libdbus being in the middle of a dispatch.
void SessionBus::onMessage(DBusMessage* message) {
	const auto shared = std::shared_ptr<DBusMessage>(dbus_message_ref(message),
		MessageDeleter());
	switch (dbus_message_get_type(message)) {
	case DBUS_MESSAGE_TYPE_METHOD_RETURN:
		schedule([this, shared]() {
			finishCall(dbus_message_get_reply_serial(shared.get()), shared.get(), {});
		});
		break;
	case DBUS_MESSAGE_TYPE_ERROR: {
		DBusError error;
		dbus_error_init(&error);
		dbus_set_error_from_message(&error, message);
		std::string text = error.message && *error.message ? error.message : error.name;
		dbus_error_free(&error);
		schedule([this, shared, text = std::move(text)]() {
			finishCall(dbus_message_get_reply_serial(shared.get()), nullptr, text);
		});
		break;
	}
	case DBUS_MESSAGE_TYPE_SIGNAL: {
		const auto value = [](const char* text) { return std::string(text ? text : ""); };
		const auto path = value(dbus_message_get_path(message));
		const auto interface = value(dbus_message_get_interface(message));
		const auto member = value(dbus_message_get_member(message));
		const auto found = signals_.find(matchRule(path, interface, member));
		if (found == signals_.end()) { break; }
		const auto handler = std::move(found->second);
		cancelSignal(path, interface, member);
		schedule([shared, handler]() { handler(shared.get()); });
		break;
	}
	default:
		break;
	}
}

void SessionBus::finishCall(const uint32_t serial, DBusMessage* reply, const std::string& error) {
	// Empty if the call has timed out already
	const auto call = calls_.extract(serial);
	if (call) { call.mapped().handler(reply, error); }
}

namespace DBusArgs {
	Options::Options(DBusMessageIter& parent) : parent_(parent) {
		check(dbus_message_iter_open_container(&parent_, DBUS_TYPE_ARRAY, "{sv}", &array_));
	}

	Options::~Options() {
		dbus_message_iter_close_container(&parent_, &array_);
	}

	Options& Options::add(const char* key, const std::string& value) {
		const char* text = value.c_str();
		add(key, DBUS_TYPE_STRING, DBUS_TYPE_STRING_AS_STRING, &text);
		return *this;
	}

	Options& Options::add(const char* key, const uint32_t value) {
		add(key, DBUS_TYPE_UINT32, DBUS_TYPE_UINT32_AS_STRING, &value);
		return *this;
	}

	void Options::add(const char* key, const int type, const char* signature, const void* value) {
		DBusMessageIter entry;
		DBusMessageIter variant;
		check(dbus_message_iter_open_container(&array_, DBUS_TYPE_DICT_ENTRY, nullptr, &entry));
		check(dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key));
		check(dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, signature, &variant));
		check(dbus_message_iter_append_basic(&variant, type, value));
		check(dbus_message_iter_close_container(&entry, &variant));
		check(dbus_message_iter_close_container(&array_, &entry));
	}

	void addString(DBusMessageIter& iter, const std::string& value) {
		const char* text = value.c_str();
		check(dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &text));
	}

	void addObjectPath(DBusMessageIter& iter, const std::string& value) {
		const char* text = value.c_str();
		check(dbus_message_iter_append_basic(&iter, DBUS_TYPE_OBJECT_PATH, &text));
	}

	std::optional<std::string> toString(DBusMessageIter iter) {
		if (dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_VARIANT) {
			DBusMessageIter value;
			dbus_message_iter_recurse(&iter, &value);
			iter = value;
		}
		const int type = dbus_message_iter_get_arg_type(&iter);
		if (type != DBUS_TYPE_STRING && type != DBUS_TYPE_OBJECT_PATH) { return std::nullopt; }
		const char* text = nullptr;
		dbus_message_iter_get_basic(&iter, &text);
		return text;
	}

	std::optional<uint32_t> toUint32(DBusMessageIter iter) {
		if (dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_VARIANT) {
			DBusMessageIter value;
			dbus_message_iter_recurse(&iter, &value);
			iter = value;
		}
		if (dbus_message_iter_get_arg_type(&iter) != DBUS_TYPE_UINT32) { return std::nullopt; }
		uint32_t number = 0;
		dbus_message_iter_get_basic(&iter, &number);
		return number;
	}

	std::optional<DBusMessageIter> find(DBusMessageIter dictionary, const std::string& key) {
		if (dbus_message_iter_get_arg_type(&dictionary) != DBUS_TYPE_ARRAY
			|| dbus_message_iter_get_element_type(&dictionary) != DBUS_TYPE_DICT_ENTRY) {
			return std::nullopt;
		}
		DBusMessageIter entry;
		dbus_message_iter_recurse(&dictionary, &entry);
		for (; dbus_message_iter_get_arg_type(&entry) == DBUS_TYPE_DICT_ENTRY;
			dbus_message_iter_next(&entry)) {
			DBusMessageIter item;
			dbus_message_iter_recurse(&entry, &item);
			if (toString(item) == key && dbus_message_iter_next(&item)) { return item; }
		}
		return std::nullopt;
	}
}
