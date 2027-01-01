#pragma once

#include <filesystem>
#include <forward_list>
#include <functional>
#include <list>
#include <memory>
#include <optional>
#include <set>
#include <string>

#include <boost/asio/io_context.hpp>
#include <boost/asio/signal_set.hpp>
#include <boost/asio/steady_timer.hpp>

#include "app/Platform.h"
#include "portable/IDeviceEnumerator.h"
#include "ui/DeviceUIState.h"

class CapturePipe;
class Clients;
class Devices;
class Keystroke;
class Server;
class Settings;
struct ClientInfo;

/// <summary>
/// The server without a user interface, shared by the terminal and the GUI programs of Linux and
/// macOS. Everything runs on the thread that calls <c>run</c>.
/// </summary>
class AppServer final : private IDeviceEvents {
public:
	/// <summary>
	/// What happens in the server. Called on the server thread. Errors that don't stop the server
	/// are reported with <c>Util::showError</c>.
	/// </summary>
	struct Events {
		/// Something the user should know.
		std::function<void(const std::string& text)> message;
		std::function<void(const std::string& name, bool sent)> keystroke;

		// The following are optional

		/// Technical information.
		std::function<void(const std::string& text)> detail;
		/// The list of devices changed. Nothing is selected if the key is empty.
		std::function<void(const std::list<DeviceUIState>& devices, std::optional<int> key)>
			deviceList;
		/// Another device was selected.
		std::function<void(std::optional<int> key)> deviceKey;
		std::function<void(const std::set<std::string>& addresses)> clients;
		/// The audio level changed, 0.0 to 1.0. Called up to 30 times a second.
		std::function<void(float peak)> peak;
	};

	/// <param name="config">Settings file, created if it doesn't exist.</param>
	/// <param name="device">Id of the device to select instead of the saved one.</param>
	/// <exception cref="std::exception">Thrown if there is no sound server.</exception>
	AppServer(const std::filesystem::path& config, std::optional<std::string> device,
		Events events);
	~AppServer() override;
	AppServer(const AppServer&) = delete;
	AppServer& operator=(const AppServer&) = delete;

	/// <summary>
	/// Runs the server until <c>stop</c>, SIGINT or SIGTERM.
	/// </summary>
	/// <exception cref="std::exception">Thrown if the server can't start or continue.</exception>
	void run();

	// Can be called from any thread

	void stop();
	void selectDevice(int deviceKey);
	void setMuted(bool muted);

private:
	void startServer();
	void onReceiveKeystroke(const Keystroke& keystroke) const;
	void initDevices();
	void shutdown();

	// IDeviceEvents

	void onDeviceAdded() override;
	void onDeviceRemoved(const std::wstring& removedDeviceId) override;
	void onDefaultDeviceChanged(const DeviceFlow flow,
		const std::optional<std::wstring>& newDeviceId) override;

	/// Selects the saved device again if capture stopped because the device was not available.
	void resumeCapture();
	void onDeviceIdUpdated(const std::optional<std::wstring>& deviceId);
	void startCapture(const std::wstring& deviceId);
	void stopCapture();
	void restartCapture();
	void onClientsUpdate(std::forward_list<ClientInfo> clients);
	void updatePeak();
	void detail(const std::string& text) const;

	const std::optional<std::string> device_;
	const Events events_;
	boost::asio::io_context ioContext_;
	std::unique_ptr<Platform> platform_;
	boost::asio::signal_set signals_;
	boost::asio::steady_timer peakTimer_;
	std::unique_ptr<Settings> settings_;
	std::shared_ptr<Clients> clients_;
	std::shared_ptr<Server> server_;
	std::unique_ptr<IKeystrokeInjector> keystrokeInjector_;
	std::unique_ptr<CapturePipe> capturePipe_;
	std::unique_ptr<Devices> devices_;
	std::optional<std::wstring> captureDeviceId_;
	std::set<std::string> clientAddresses_;
	/// Nothing was selected at the start because playback devices couldn't be captured
	bool selectPlaybackLater_ = false;
	bool muted_ = false;
	float lastPeak_ = 0.0f;
};
