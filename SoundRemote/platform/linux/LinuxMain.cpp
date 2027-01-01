#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <forward_list>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

#include <boost/asio/error.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/signal_set.hpp>
#include <version.h>

#include "Settings.h"
#include "audio/CapturePipe.h"
#include "common/Util.h"
#include "domain/Clients.h"
#include "domain/Devices.h"
#include "domain/Keystroke.h"
#include "network/NetUtil.h"
#include "network/Server.h"
#include "platform/linux/DesktopMediaKeys.h"
#include "platform/linux/DesktopSession.h"
#include "platform/linux/MediaPlayers.h"
#ifdef SOUNDREMOTE_HAS_LIBEI
#include "platform/linux/PortalKeystrokeInjector.h"
#endif
#include "platform/linux/PulseAudioCapture.h"
#include "platform/linux/PulseContext.h"
#include "platform/linux/PulseDeviceEnumerator.h"
#include "platform/linux/PulseVolume.h"
#include "platform/linux/SessionBus.h"
#include "platform/linux/X11KeystrokeInjector.h"
#include "portable/AudioError.h"
#include "portable/IKeystrokeInjector.h"
#include "portable/IMessageBox.h"

using namespace std::placeholders;

namespace {
	constexpr auto usage =
		"Usage: SoundRemote [options]\n"
		"\n"
		"Streams audio of this computer to SoundRemote clients. Press Ctrl+C to stop.\n"
		"\n"
		"  --list-devices  list the audio devices and exit\n"
		"  --device ID     capture this device and remember it. ID is one from --list-devices,\n"
		"                  \"default_playback\" or \"default_recording\"\n"
		"  --config FILE   settings file, by default ~/.config/soundremote/settings.ini\n"
		"  --version       show the version and exit\n"
		"  --help          show this help and exit\n";

	struct Options {
		bool listDevices = false;
		std::optional<std::string> device;
		std::filesystem::path config;
	};

	class ConsoleMessageBox final : public IMessageBox {
	public:
		void showError(const std::wstring& text) override {
			std::cerr << "Error: " << Util::toUtf8(text) << std::endl;
		}
		void showInfo(const std::wstring& text, const std::wstring& caption) override {
			std::cout << Util::toUtf8(caption) << ": " << Util::toUtf8(text) << std::endl;
		}
	};

	std::filesystem::path defaultConfigPath() {
		const auto fileName = std::filesystem::path("soundremote") / "settings.ini";
		// The specification requires to ignore relative paths
		const char* configHome = std::getenv("XDG_CONFIG_HOME");
		if (configHome && std::filesystem::path(configHome).is_absolute()) {
			return configHome / fileName;
		}
		const char* home = std::getenv("HOME");
		if (!home || !*home) {
			throw std::runtime_error("HOME is not set, use --config to set the settings file.");
		}
		return std::filesystem::path(home) / ".config" / fileName;
	}

	/// <summary>
	/// Command line server. Everything except for PulseAudio callbacks runs on the main thread.
	/// </summary>
	class LinuxApp final : private IDeviceEvents {
	public:
		explicit LinuxApp(const Options& options)
			: options_(options), pulse_(std::make_shared<PulseContext>("SoundRemote")),
			enumerator_(pulse_, ioContext_), signals_(ioContext_, SIGINT, SIGTERM) {
		}

		~LinuxApp() override {
			enumerator_.unregisterDeviceEvents();
			pulse_->setDisconnectCallback(nullptr);
		}

		int listDevices() {
			for (const auto flow : { DeviceFlow::render, DeviceFlow::capture }) {
				std::cout << (DeviceFlow::render == flow ? "Playback devices:\n"
					: "Recording devices:\n");
				const auto defaultId = enumerator_.getDefaultDeviceId(flow);
				for (const auto& device : enumerator_.getEndpointDevices(flow)) {
					std::cout << (device.id == defaultId ? "  * " : "    ")
						<< Util::toUtf8(device.name) << "\n      " << Util::toUtf8(device.id) << '\n';
				}
			}
			std::cout << "* is the system default" << std::endl;
			return EXIT_SUCCESS;
		}

		int run() {
			std::filesystem::create_directories(
				std::filesystem::absolute(options_.config).parent_path());
			settings_ = std::make_unique<Settings>(options_.config.string());
			pulse_->setDisconnectCallback([this]() {
				boost::asio::post(ioContext_, []() {
					throw std::runtime_error("Lost connection to the sound server.");
				});
			});
			signals_.async_wait([this](const boost::system::error_code& ec, int) {
				if (!ec) { shutdown(); }
			});
			startServer();
			initDevices();
			return eventLoop();
		}

	private:
		void startServer() {
			clients_ = std::make_shared<Clients>();
			clients_->addClientsListener(std::bind(&LinuxApp::onClientsUpdate, this, _1));
			const auto serverPort = settings_->getServerPort();
			try {
				server_ = std::make_shared<Server>(settings_->getClientPort(), serverPort, ioContext_,
					clients_);
			} catch (const boost::system::system_error& e) {
				if (e.code() != boost::asio::error::address_in_use) { throw; }
				throw std::runtime_error("UDP port " + std::to_string(serverPort)
					+ " is already in use. Is another SoundRemote server running?");
			}
			clients_->addClientsListener(std::bind(&Server::onClientsUpdate, server_.get(), _1));
			server_->setKeystrokeCallback(
				[this](const Keystroke& keystroke) { onReceiveKeystroke(keystroke); });

			std::cout << "SoundRemote " << SOUNDERMOTE_VERSION_STRING << ", UDP port " << serverPort
				<< ". Addresses of this computer:";
			for (const auto& address : Net::getLocalAddresses()) {
				std::cout << ' ' << Util::toUtf8(address);
			}
			std::cout << std::endl;
			initKeystrokes();
		}

		void initKeystrokes() {
			const auto session = detectDesktopSession(std::getenv("XDG_SESSION_TYPE"),
				std::getenv("WAYLAND_DISPLAY"), std::getenv("DISPLAY"));
			const auto report = [](const std::string& message) {
				std::cout << message << std::endl;
			};
			if (session == DesktopSession::x11) {
				auto injector = std::make_unique<X11KeystrokeInjector>();
				if (injector->isAvailable()) {
					keystrokeInjector_ = std::move(injector);
					return;
				}
				report("Couldn't connect to the X server.");
			} else if (session == DesktopSession::none) {
				report("There is no desktop session.");
			}

			std::shared_ptr<SessionBus> bus;
			try {
				bus = std::make_shared<SessionBus>(ioContext_);
			} catch (const std::runtime_error& e) {
				report(std::string("Only volume keys work. ") + e.what());
			}
			std::unique_ptr<IKeystrokeInjector> otherKeys;
			if (bus && session == DesktopSession::wayland) {
#ifdef SOUNDREMOTE_HAS_LIBEI
				otherKeys = std::make_unique<PortalKeystrokeInjector>(ioContext_, bus,
					PortalKeystrokeInjector::TokenStorage{
						[this]() { return settings_->getKeyboardPermissionToken(); },
						[this](const std::string& token) {
							settings_->setKeyboardPermissionToken(token);
						}
					}, report);
#else
				report("Only media and volume keys work: SoundRemote was built without libei.");
#endif
			} else if (bus) {
				report("Only media and volume keys work.");
			}
			keystrokeInjector_ = std::make_unique<DesktopMediaKeys>(
				std::make_unique<PulseVolume>(pulse_),
				bus ? std::make_unique<MediaPlayers>(bus) : nullptr, std::move(otherKeys), report);
		}

		void onReceiveKeystroke(const Keystroke& keystroke) const {
			const bool sent = keystrokeInjector_ && keystrokeInjector_->send(keystroke);
			std::cout << (sent ? "Keystroke: " : "Keystroke ignored: ")
				<< Util::toUtf8(keystroke.toString()) << std::endl;
		}

		void initDevices() {
			devices_ = std::make_unique<Devices>(
				[this]() { return settings_->getCaptureDevice(); },
				[this](std::wstring id) { settings_->setCaptureDevice(id); },
				[this](DeviceFlow flow) { return enumerator_.getEndpointDevices(flow); },
				[this](DeviceFlow flow) { return enumerator_.getDefaultDeviceId(flow); },
				[](const std::list<DeviceUIState>&, std::optional<int>) {},
				[](std::optional<int>) {},
				[this](std::optional<std::wstring> id) { onDeviceIdUpdated(id); }
			);
			enumerator_.registerDeviceEvents(this);
			if (options_.device) {
				const auto previousDevice = settings_->getCaptureDevice();
				settings_->setCaptureDevice(Util::fromUtf8(*options_.device));
				if (!devices_->loadDevice()) {
					settings_->setCaptureDevice(previousDevice);
					throw std::runtime_error("Device \"" + *options_.device
						+ "\" is not available, see --list-devices.");
				}
			} else if (!devices_->loadDevice()) {
				devices_->selectDefaultDevice();
			}
			if (!captureDeviceId_) {
				std::cout << "No audio device is available, waiting for one." << std::endl;
			}
		}

		int eventLoop() {
			for (;;) {
				try {
					ioContext_.run();
					return EXIT_SUCCESS;
				} catch (const Audio::Error& e) {
					Util::showError(e.what());
					stopCapture();
					captureDeviceId_.reset();
				}
			}
		}

		void shutdown() {
			std::cout << "Stopping." << std::endl;
			try {
				server_->sendDisconnectBlocking();
			} catch (const boost::system::system_error& e) {
				// Clients will notice by timeout
				Util::showError(e.what());
			}
			stopCapture();
			ioContext_.stop();
		}

		// IDeviceEvents

		void onDeviceAdded() override {
			devices_->onDeviceAdded();
			resumeCapture();
		}

		void onDeviceRemoved(const std::wstring& removedDeviceId) override {
			devices_->onDeviceRemoved(removedDeviceId);
		}

		void onDefaultDeviceChanged(const DeviceFlow flow,
			const std::optional<std::wstring>& newDeviceId) override {
			devices_->onDefaultDeviceChanged(flow, newDeviceId);
			// PipeWire has no default device for a moment after the current one is removed
			resumeCapture();
		}

		/// Selects the saved device again if capture stopped because the device was not available.
		void resumeCapture() {
			if (!captureDeviceId_) { devices_->loadDevice(); }
		}

		// Capture

		void onDeviceIdUpdated(const std::optional<std::wstring>& deviceId) {
			if (deviceId == captureDeviceId_) { return; }
			captureDeviceId_ = deviceId;
			// Posted so that a capture error doesn't interrupt the device update
			boost::asio::post(ioContext_, [this]() {
				stopCapture();
				if (captureDeviceId_) {
					startCapture(*captureDeviceId_);
				} else {
					std::cout << "The audio device was removed, waiting for it." << std::endl;
				}
			});
		}

		void startCapture(const std::wstring& deviceId) {
			capturePipe_ = std::make_unique<CapturePipe>(
				deviceId,
				std::make_unique<PulseAudioCapture>(pulse_, ioContext_),
				nullptr,	// PulseAudioCapture never needs a resampler
				server_, ioContext_, false);
			clients_->addClientsListener(
				std::bind(&CapturePipe::onClientsUpdate, capturePipe_.get(), _1));
			capturePipe_->start();
			std::cout << "Capturing " << Util::toUtf8(deviceId) << std::endl;
		}

		void stopCapture() {
			if (!capturePipe_) { return; }
			clients_->removeClientsListener(
				std::bind(&CapturePipe::onClientsUpdate, capturePipe_.get(), _1));
			capturePipe_.reset();
		}

		void onClientsUpdate(std::forward_list<ClientInfo> clients) {
			std::set<std::string> addresses;
			for (const auto& client : clients) {
				addresses.insert(client.address.to_string());
			}
			for (const auto& address : addresses) {
				if (!clientAddresses_.contains(address)) {
					std::cout << "Client connected: " << address << std::endl;
				}
			}
			for (const auto& address : clientAddresses_) {
				if (!addresses.contains(address)) {
					std::cout << "Client disconnected: " << address << std::endl;
				}
			}
			clientAddresses_ = std::move(addresses);
		}

		const Options options_;
		boost::asio::io_context ioContext_;
		std::shared_ptr<PulseContext> pulse_;
		PulseDeviceEnumerator enumerator_;
		boost::asio::signal_set signals_;
		std::unique_ptr<Settings> settings_;
		std::shared_ptr<Clients> clients_;
		std::shared_ptr<Server> server_;
		std::unique_ptr<IKeystrokeInjector> keystrokeInjector_;
		std::unique_ptr<CapturePipe> capturePipe_;
		std::unique_ptr<Devices> devices_;
		std::optional<std::wstring> captureDeviceId_;
		std::set<std::string> clientAddresses_;
	};
}

int main(int argc, char* argv[]) {
	ConsoleMessageBox messageBox;
	Util::setMessageBox(&messageBox);
	int result = EXIT_FAILURE;
	try {
		Options options;
		for (int i = 1; i < argc; ++i) {
			const std::string argument = argv[i];
			if (argument == "--help") {
				std::cout << usage;
				return EXIT_SUCCESS;
			}
			if (argument == "--version") {
				std::cout << "SoundRemote " << SOUNDERMOTE_VERSION_STRING << std::endl;
				return EXIT_SUCCESS;
			}
			if (argument == "--list-devices") {
				options.listDevices = true;
			} else if ((argument == "--device" || argument == "--config") && i + 1 < argc) {
				const std::string value = argv[++i];
				if (argument == "--device") {
					options.device = value;
				} else {
					options.config = value;
				}
			} else {
				std::cerr << "Unknown option or missing value: " << argument << "\n\n" << usage;
				return EXIT_FAILURE;
			}
		}
		if (options.config.empty() && !options.listDevices) {
			options.config = defaultConfigPath();
		}
		LinuxApp app(options);
		result = options.listDevices ? app.listDevices() : app.run();
	} catch (const std::exception& e) {
		Util::showError(e.what());
	}
	Util::setMessageBox(nullptr);
	return result;
}
