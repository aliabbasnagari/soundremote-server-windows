#include "LinuxServer.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <functional>
#include <stdexcept>
#include <utility>

#include <boost/asio/error.hpp>
#include <boost/asio/post.hpp>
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
#include "platform/linux/PulseVolume.h"
#include "platform/linux/SessionBus.h"
#include "platform/linux/X11KeystrokeInjector.h"
#include "portable/AudioError.h"
#include "portable/IKeystrokeInjector.h"

using namespace std::placeholders;

namespace {
	constexpr auto peakPeriod = std::chrono::milliseconds(33);
}

LinuxServer::LinuxServer(const std::filesystem::path& config, std::optional<std::string> device,
	Events events)
	: device_(std::move(device)), events_(std::move(events)),
	pulse_(std::make_shared<PulseContext>("SoundRemote")), enumerator_(pulse_, ioContext_),
	signals_(ioContext_, SIGINT, SIGTERM), peakTimer_(ioContext_) {
	std::filesystem::create_directories(std::filesystem::absolute(config).parent_path());
	settings_ = std::make_unique<Settings>(config.string());
}

LinuxServer::~LinuxServer() {
	enumerator_.unregisterDeviceEvents();
	pulse_->setDisconnectCallback(nullptr);
}

std::filesystem::path LinuxServer::defaultConfigPath() {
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

void LinuxServer::run() {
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
	if (events_.peak) { updatePeak(); }
	for (;;) {
		try {
			ioContext_.run();
			return;
		} catch (const Audio::Error& e) {
			Util::showError(e.what());
			stopCapture();
			captureDeviceId_.reset();
		}
	}
}

void LinuxServer::stop() {
	boost::asio::post(ioContext_, [this]() { shutdown(); });
}

void LinuxServer::selectDevice(const int deviceKey) {
	boost::asio::post(ioContext_, [this, deviceKey]() { devices_->onDeviceSelected(deviceKey); });
}

void LinuxServer::setMuted(const bool muted) {
	boost::asio::post(ioContext_, [this, muted]() {
		muted_ = muted;
		if (capturePipe_) { capturePipe_->setMuted(muted); }
	});
}

void LinuxServer::startServer() {
	clients_ = std::make_shared<Clients>();
	clients_->addClientsListener(std::bind(&LinuxServer::onClientsUpdate, this, _1));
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

	auto banner = std::string("SoundRemote ") + SOUNDERMOTE_VERSION_STRING + ", UDP port "
		+ std::to_string(serverPort) + ". Addresses of this computer:";
	for (const auto& address : Net::getLocalAddresses()) {
		banner += ' ' + Util::toUtf8(address);
	}
	detail(banner);
	initKeystrokes();
}

void LinuxServer::initKeystrokes() {
	const auto session = detectDesktopSession(std::getenv("XDG_SESSION_TYPE"),
		std::getenv("WAYLAND_DISPLAY"), std::getenv("DISPLAY"));
	const auto report = [this](const std::string& message) { events_.message(message); };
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

void LinuxServer::onReceiveKeystroke(const Keystroke& keystroke) const {
	const bool sent = keystrokeInjector_ && keystrokeInjector_->send(keystroke);
	events_.keystroke(Util::toUtf8(keystroke.toString()), sent);
}

void LinuxServer::initDevices() {
	devices_ = std::make_unique<Devices>(
		[this]() { return settings_->getCaptureDevice(); },
		[this](std::wstring id) { settings_->setCaptureDevice(id); },
		[this](DeviceFlow flow) { return enumerator_.getEndpointDevices(flow); },
		[this](DeviceFlow flow) { return enumerator_.getDefaultDeviceId(flow); },
		[this](const std::list<DeviceUIState>& devices, std::optional<int> key) {
			if (events_.deviceList) { events_.deviceList(devices, key); }
		},
		[this](std::optional<int> key) {
			if (events_.deviceKey) { events_.deviceKey(key); }
		},
		[this](std::optional<std::wstring> id) { onDeviceIdUpdated(id); }
	);
	enumerator_.registerDeviceEvents(this);
	if (device_) {
		const auto previousDevice = settings_->getCaptureDevice();
		settings_->setCaptureDevice(Util::fromUtf8(*device_));
		if (!devices_->loadDevice()) {
			settings_->setCaptureDevice(previousDevice);
			throw std::runtime_error("Device \"" + *device_
				+ "\" is not available, see --list-devices.");
		}
	} else if (!devices_->loadDevice()) {
		devices_->selectDefaultDevice();
	}
	if (!captureDeviceId_) {
		events_.message("No audio device is available, waiting for one.");
	}
}

void LinuxServer::shutdown() {
	detail("Stopping.");
	try {
		server_->sendDisconnectBlocking();
	} catch (const boost::system::system_error& e) {
		// Clients will notice by timeout
		Util::showError(e.what());
	}
	stopCapture();
	ioContext_.stop();
}

void LinuxServer::onDeviceAdded() {
	devices_->onDeviceAdded();
	resumeCapture();
}

void LinuxServer::onDeviceRemoved(const std::wstring& removedDeviceId) {
	devices_->onDeviceRemoved(removedDeviceId);
}

void LinuxServer::onDefaultDeviceChanged(const DeviceFlow flow,
	const std::optional<std::wstring>& newDeviceId) {
	devices_->onDefaultDeviceChanged(flow, newDeviceId);
	// PipeWire has no default device for a moment after the current one is removed
	resumeCapture();
}

void LinuxServer::resumeCapture() {
	if (!captureDeviceId_) { devices_->loadDevice(); }
}

void LinuxServer::onDeviceIdUpdated(const std::optional<std::wstring>& deviceId) {
	if (deviceId == captureDeviceId_) { return; }
	captureDeviceId_ = deviceId;
	// Posted so that a capture error doesn't interrupt the device update
	boost::asio::post(ioContext_, [this]() {
		stopCapture();
		if (captureDeviceId_) {
			startCapture(*captureDeviceId_);
		} else {
			events_.message("The audio device was removed, waiting for it.");
		}
	});
}

void LinuxServer::startCapture(const std::wstring& deviceId) {
	capturePipe_ = std::make_unique<CapturePipe>(
		deviceId,
		std::make_unique<PulseAudioCapture>(pulse_, ioContext_),
		nullptr,	// PulseAudioCapture never needs a resampler
		server_, ioContext_, muted_);
	clients_->addClientsListener(
		std::bind(&CapturePipe::onClientsUpdate, capturePipe_.get(), _1));
	capturePipe_->start();
	detail("Capturing " + Util::toUtf8(deviceId));
}

void LinuxServer::stopCapture() {
	if (!capturePipe_) { return; }
	clients_->removeClientsListener(
		std::bind(&CapturePipe::onClientsUpdate, capturePipe_.get(), _1));
	capturePipe_.reset();
}

void LinuxServer::onClientsUpdate(std::forward_list<ClientInfo> clients) {
	std::set<std::string> addresses;
	for (const auto& client : clients) {
		addresses.insert(client.address.to_string());
	}
	if (addresses == clientAddresses_) { return; }
	for (const auto& address : addresses) {
		if (!clientAddresses_.contains(address)) {
			events_.message("Client connected: " + address);
		}
	}
	for (const auto& address : clientAddresses_) {
		if (!addresses.contains(address)) {
			events_.message("Client disconnected: " + address);
		}
	}
	clientAddresses_ = std::move(addresses);
	if (events_.clients) { events_.clients(clientAddresses_); }
}

void LinuxServer::updatePeak() {
	// The backend reports -1 until it has any audio
	const float peak = capturePipe_ ? std::max(capturePipe_->getPeakValue(), 0.0f) : 0.0f;
	if (peak != lastPeak_) {
		lastPeak_ = peak;
		events_.peak(peak);
	}
	peakTimer_.expires_after(peakPeriod);
	peakTimer_.async_wait([this](const boost::system::error_code& ec) {
		if (!ec) { updatePeak(); }
	});
}

void LinuxServer::detail(const std::string& text) const {
	if (events_.detail) { events_.detail(text); }
}
