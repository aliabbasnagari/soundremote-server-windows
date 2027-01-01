#include "AppServer.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <functional>
#include <stdexcept>
#include <utility>

#include <boost/asio/error.hpp>
#include <boost/asio/post.hpp>
#include <version.h>

#include "Settings.h"
#include "audio/CapturePipe.h"
#include "audio/SoxrResampler.h"
#include "common/Util.h"
#include "domain/Clients.h"
#include "domain/Devices.h"
#include "domain/Keystroke.h"
#include "network/NetUtil.h"
#include "network/Server.h"
#include "portable/AudioError.h"
#include "portable/IAudioCaptureBackend.h"
#include "portable/IKeystrokeInjector.h"

using namespace std::placeholders;

namespace {
	constexpr auto peakPeriod = std::chrono::milliseconds(33);
}

AppServer::AppServer(const std::filesystem::path& config, std::optional<std::string> device,
	Events events)
	: device_(std::move(device)), events_(std::move(events)),
	platform_(Platform::create(ioContext_)), signals_(ioContext_, SIGINT, SIGTERM), peakTimer_(ioContext_) {
	std::filesystem::create_directories(std::filesystem::absolute(config).parent_path());
	settings_ = std::make_unique<Settings>(config.string());
}

AppServer::~AppServer() {
	platform_->deviceEnumerator().unregisterDeviceEvents();
}

void AppServer::run() {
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

void AppServer::stop() {
	boost::asio::post(ioContext_, [this]() { shutdown(); });
}

void AppServer::selectDevice(const int deviceKey) {
	boost::asio::post(ioContext_, [this, deviceKey]() { devices_->onDeviceSelected(deviceKey); });
}

void AppServer::setMuted(const bool muted) {
	boost::asio::post(ioContext_, [this, muted]() {
		muted_ = muted;
		if (capturePipe_) { capturePipe_->setMuted(muted); }
	});
}

void AppServer::startServer() {
	clients_ = std::make_shared<Clients>();
	clients_->addClientsListener(std::bind(&AppServer::onClientsUpdate, this, _1));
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
	keystrokeInjector_ = platform_->createKeystrokeInjector(*settings_, events_.message);
}

void AppServer::onReceiveKeystroke(const Keystroke& keystroke) const {
	const bool sent = keystrokeInjector_ && keystrokeInjector_->send(keystroke);
	events_.keystroke(Util::toUtf8(keystroke.toString()), sent);
}

void AppServer::initDevices() {
	auto& enumerator = platform_->deviceEnumerator();
	devices_ = std::make_unique<Devices>(
		[this]() { return settings_->getCaptureDevice(); },
		[this](std::wstring id) { settings_->setCaptureDevice(id); },
		[&enumerator](DeviceFlow flow) { return enumerator.getEndpointDevices(flow); },
		[&enumerator](DeviceFlow flow) { return enumerator.getDefaultDeviceId(flow); },
		[this](const std::list<DeviceUIState>& devices, std::optional<int> key) {
			if (events_.deviceList) { events_.deviceList(devices, key); }
		},
		[this](std::optional<int> key) {
			if (events_.deviceKey) { events_.deviceKey(key); }
		},
		[this](std::optional<std::wstring> id) { onDeviceIdUpdated(id); }
	);
	enumerator.registerDeviceEvents(this);
	if (device_) {
		const auto previousDevice = settings_->getCaptureDevice();
		settings_->setCaptureDevice(Util::fromUtf8(*device_));
		if (!devices_->loadDevice()) {
			settings_->setCaptureDevice(previousDevice);
			throw std::runtime_error("Device \"" + *device_
				+ "\" is not available, see --list-devices.");
		}
	} else if (!devices_->loadDevice()) {
		if (const auto problem = platform_->playbackProblem()) {
			// Streaming the microphone instead would be a bad surprise
			events_.message(*problem);
			selectPlaybackLater_ = true;
			return;
		}
		devices_->selectDefaultDevice();
	}
	if (!captureDeviceId_) {
		events_.message("No audio device is available, waiting for one.");
	}
}

void AppServer::shutdown() {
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

void AppServer::onDeviceAdded() {
	devices_->onDeviceAdded();
	resumeCapture();
}

void AppServer::onDeviceRemoved(const std::wstring& removedDeviceId) {
	devices_->onDeviceRemoved(removedDeviceId);
}

void AppServer::onDefaultDeviceChanged(const DeviceFlow flow,
	const std::optional<std::wstring>& newDeviceId) {
	devices_->onDefaultDeviceChanged(flow, newDeviceId);
	// PipeWire has no default device for a moment after the current one is removed
	resumeCapture();
}

void AppServer::resumeCapture() {
	if (captureDeviceId_ || devices_->loadDevice()) { return; }
	if (selectPlaybackLater_ && !platform_->playbackProblem()) {
		selectPlaybackLater_ = false;
		devices_->selectDefaultDevice();
	}
}

void AppServer::onDeviceIdUpdated(const std::optional<std::wstring>& deviceId) {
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

void AppServer::startCapture(const std::wstring& deviceId) {
	capturePipe_ = std::make_unique<CapturePipe>(
		deviceId,
		platform_->createCapture([this]() { restartCapture(); }, events_.message),
		[](const Audio::Format& input, const Audio::Format& output) {
			return std::make_unique<SoxrResampler>(input, output);
		},
		server_, ioContext_, muted_);
	clients_->addClientsListener(
		std::bind(&CapturePipe::onClientsUpdate, capturePipe_.get(), _1));
	capturePipe_->start();
	detail("Capturing " + Util::toUtf8(deviceId));
}

void AppServer::stopCapture() {
	if (!capturePipe_) { return; }
	clients_->removeClientsListener(
		std::bind(&CapturePipe::onClientsUpdate, capturePipe_.get(), _1));
	capturePipe_.reset();
}

void AppServer::restartCapture() {
	if (!captureDeviceId_) { return; }
	stopCapture();
	startCapture(*captureDeviceId_);
}

void AppServer::onClientsUpdate(std::forward_list<ClientInfo> clients) {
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

void AppServer::updatePeak() {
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

void AppServer::detail(const std::string& text) const {
	if (events_.detail) { events_.detail(text); }
}
