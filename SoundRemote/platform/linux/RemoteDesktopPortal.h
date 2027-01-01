#pragma once

#include <functional>
#include <memory>
#include <string>

#include <dbus/dbus.h>

class SessionBus;

/// <summary>
/// Asks the desktop for permission to control the keyboard, with the RemoteDesktop interface of
/// xdg-desktop-portal. The desktop shows a dialog, unless the user has allowed it permanently.
/// </summary>
class RemoteDesktopPortal {
public:
	enum class Status { granted, denied, failed };
	struct Result {
		Status status = Status::failed;
		/// Socket to send the input to. The receiver must close it. Only if granted.
		int eisSocket = -1;
		/// Pass it the next time to not ask the user again. Each one can be used once. Empty if the
		/// user allowed it only for now.
		std::string restoreToken;
		/// Only if failed
		std::string error;
	};
	using ResultHandler = std::function<void(const Result&)>;

	explicit RemoteDesktopPortal(std::shared_ptr<SessionBus> bus);

	/// <summary>
	/// Checks if the desktop can give access to the keyboard.
	/// </summary>
	void checkAvailable(std::function<void(bool available)> onResult);

	/// <summary>
	/// Requests access. The result can take as long as the user needs to answer. Must not be called
	/// again before that.
	/// </summary>
	/// <param name="restoreToken">Token from the previous result, can be empty.</param>
	void requestKeyboard(const std::string& restoreToken, ResultHandler onResult);

	/// Ends the access given by the last request.
	void close();

private:
	using AddArguments = std::function<void(DBusMessageIter& arguments,
		const std::string& handleToken)>;
	using ResponseHandler = std::function<void(DBusMessageIter& results)>;

	/// Calls a portal method that answers with a Response signal.
	void request(const std::string& method, const AddArguments& addArguments,
		ResponseHandler onResponse);
	void selectDevices(const std::string& restoreToken);
	void start();
	void connectToEis(const std::string& newRestoreToken);
	void finish(const Result& result);
	void fail(const std::string& error);
	std::string newToken();

	const std::shared_ptr<SessionBus> bus_;
	ResultHandler onResult_;
	std::string session_;
	unsigned int tokenCount_ = 0;
};
