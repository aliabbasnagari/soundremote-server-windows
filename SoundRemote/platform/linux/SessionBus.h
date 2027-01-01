#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <boost/asio/io_context.hpp>
#include <boost/asio/posix/stream_descriptor.hpp>
#include <boost/asio/steady_timer.hpp>
#include <dbus/dbus.h>

/// <summary>
/// Connection to the D-Bus session bus. Never blocks after it is created, all handlers run on the
/// <c>io_context</c> thread.
/// </summary>
class SessionBus {
public:
	struct MessageDeleter {
		void operator()(DBusMessage* message) const { dbus_message_unref(message); }
	};
	using MessagePtr = std::unique_ptr<DBusMessage, MessageDeleter>;

	/// <summary>
	/// Receives the reply to a method call. On failure the message is <c>nullptr</c>, and the error
	/// is not empty.
	/// </summary>
	using ReplyHandler = std::function<void(DBusMessage* reply, const std::string& error)>;
	using SignalHandler = std::function<void(DBusMessage* signal)>;

	/// <exception cref="std::runtime_error">Thrown if there is no session bus.</exception>
	explicit SessionBus(boost::asio::io_context& ioContext);
	~SessionBus();
	SessionBus(const SessionBus&) = delete;
	SessionBus& operator=(const SessionBus&) = delete;

	static MessagePtr newCall(const std::string& service, const std::string& path,
		const std::string& interface, const std::string& method);
	/// Creates a call to get a D-Bus property.
	static MessagePtr newPropertyGet(const std::string& service, const std::string& path,
		const std::string& interface, const std::string& property);

	/// <summary>
	/// Calls a method. The handler is called exactly once, unless the connection is destroyed first.
	/// It is never called from inside this function.
	/// </summary>
	void call(MessagePtr message, ReplyHandler handler,
		std::chrono::milliseconds timeout = std::chrono::seconds(25));

	/// <summary>
	/// Calls the handler for the next signal from this object, only once.
	/// </summary>
	void onNextSignal(const std::string& path, const std::string& interface,
		const std::string& member, SignalHandler handler);
	/// Forgets the handler set with <c>onNextSignal</c>, if any.
	void cancelSignal(const std::string& path, const std::string& interface,
		const std::string& member);

	/// Name of this connection on the bus, like ":1.42".
	std::string uniqueName() const;

private:
	struct PendingCall {
		ReplyHandler handler;
		std::unique_ptr<boost::asio::steady_timer> timer;
	};
	struct ConnectionCloser {
		void operator()(DBusConnection* connection) const;
	};

	void waitForData();
	void processMessages();
	void schedule(std::function<void()> action);
	void onMessage(DBusMessage* message);
	void finishCall(uint32_t serial, DBusMessage* reply, const std::string& error);

	boost::asio::io_context& ioContext_;
	std::unique_ptr<DBusConnection, ConnectionCloser> connection_;
	boost::asio::posix::stream_descriptor socket_;
	std::map<uint32_t, PendingCall> calls_;
	/// Match rule -> handler
	std::map<std::string, SignalHandler> signals_;
	/// Lets handlers that are already queued notice that this object is gone.
	const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

/// <summary>
/// Reading and writing of D-Bus message arguments.
/// </summary>
namespace DBusArgs {
	/// <summary>
	/// Adds an <c>a{sv}</c> argument. It is complete when this object is destroyed.
	/// </summary>
	class Options {
	public:
		explicit Options(DBusMessageIter& parent);
		~Options();
		Options(const Options&) = delete;
		Options& operator=(const Options&) = delete;
		Options& add(const char* key, const std::string& value);
		Options& add(const char* key, uint32_t value);
	private:
		void add(const char* key, int type, const char* signature, const void* value);
		DBusMessageIter& parent_;
		DBusMessageIter array_;
	};

	void addString(DBusMessageIter& iter, const std::string& value);
	void addObjectPath(DBusMessageIter& iter, const std::string& value);

	/// The argument at the iterator, unwrapped if it is a variant. Empty if the type is different.
	std::optional<std::string> toString(DBusMessageIter iter);
	std::optional<uint32_t> toUint32(DBusMessageIter iter);

	/// <summary>
	/// Finds a value in an <c>a{sv}</c> argument.
	/// </summary>
	std::optional<DBusMessageIter> find(DBusMessageIter dictionary, const std::string& key);
}
