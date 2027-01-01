#include "app/Platform.h"

#include <cstdlib>
#include <stdexcept>
#include <utility>

#include <boost/asio/post.hpp>

#include "Settings.h"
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
#include "portable/IKeystrokeInjector.h"

namespace {
	class LinuxPlatform final : public Platform {
	public:
		explicit LinuxPlatform(boost::asio::io_context& ioContext)
			: ioContext_(ioContext), pulse_(std::make_shared<PulseContext>("SoundRemote")),
			enumerator_(pulse_, ioContext) {
			pulse_->setDisconnectCallback([&ioContext]() {
				boost::asio::post(ioContext, []() {
					throw std::runtime_error("Lost connection to the sound server.");
				});
			});
		}

		~LinuxPlatform() override {
			pulse_->setDisconnectCallback(nullptr);
		}

		// Platform

		IDeviceEnumerator& deviceEnumerator() override { return enumerator_; }

		// The sound server converts audio to the requested format, so a restart is never needed
		std::unique_ptr<IAudioCaptureBackend> createCapture(std::function<void()>, Report)
			override {
			return std::make_unique<PulseAudioCapture>(pulse_, ioContext_);
		}

		std::unique_ptr<IKeystrokeInjector> createKeystrokeInjector(Settings& settings,
			Report report) override;

	private:
		boost::asio::io_context& ioContext_;
		std::shared_ptr<PulseContext> pulse_;
		PulseDeviceEnumerator enumerator_;
	};
}

std::unique_ptr<Platform> Platform::create(boost::asio::io_context& ioContext) {
	return std::make_unique<LinuxPlatform>(ioContext);
}

std::filesystem::path Platform::defaultConfigPath() {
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

const char* Platform::defaultConfigDescription() {
	return "~/.config/soundremote/settings.ini";
}

std::unique_ptr<IKeystrokeInjector> LinuxPlatform::createKeystrokeInjector(Settings& settings,
	Report report) {
	const auto session = detectDesktopSession(std::getenv("XDG_SESSION_TYPE"),
		std::getenv("WAYLAND_DISPLAY"), std::getenv("DISPLAY"));
	if (session == DesktopSession::x11) {
		auto injector = std::make_unique<X11KeystrokeInjector>();
		if (injector->isAvailable()) {
			return injector;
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
				[&settings]() { return settings.getKeyboardPermissionToken(); },
				[&settings](const std::string& token) {
					settings.setKeyboardPermissionToken(token);
				}
			}, report);
#else
		report("Only media and volume keys work: SoundRemote was built without libei.");
#endif
	} else if (bus) {
		report("Only media and volume keys work.");
	}
	return std::make_unique<DesktopMediaKeys>(
		std::make_unique<PulseVolume>(pulse_),
		bus ? std::make_unique<MediaPlayers>(bus) : nullptr, std::move(otherKeys), report);
}
