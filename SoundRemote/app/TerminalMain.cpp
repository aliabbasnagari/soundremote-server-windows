#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

#include <boost/asio/io_context.hpp>
#include <version.h>

#include "app/AppServer.h"
#include "app/Platform.h"
#include "common/Util.h"
#include "portable/IDeviceEnumerator.h"
#include "portable/IMessageBox.h"

namespace {
	const auto usage = std::string(
		"Usage: SoundRemote [options]\n"
		"\n"
		"Streams audio of this computer to SoundRemote clients. Press Ctrl+C to stop.\n"
		"There is also a version with a window. Both use the same settings.\n"
		"\n"
		"  --list-devices  list the audio devices and exit\n"
		"  --device ID     capture this device and remember it. ID is one from --list-devices,\n"
		"                  \"default_playback\" or \"default_recording\"\n"
		"  --config FILE   settings file, by default\n"
		"                  ") + Platform::defaultConfigDescription() + "\n"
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

	void listDevices() {
		boost::asio::io_context ioContext;
		const auto platform = Platform::create(ioContext);
		auto& enumerator = platform->deviceEnumerator();
		for (const auto flow : { DeviceFlow::render, DeviceFlow::capture }) {
			std::cout << (DeviceFlow::render == flow ? "Playback devices:\n"
				: "Recording devices:\n");
			const auto defaultId = enumerator.getDefaultDeviceId(flow);
			for (const auto& device : enumerator.getEndpointDevices(flow)) {
				std::cout << (device.id == defaultId ? "  * " : "    ")
					<< Util::toUtf8(device.name) << "\n      " << Util::toUtf8(device.id) << '\n';
			}
		}
		std::cout << "* is the system default" << std::endl;
		if (const auto problem = platform->playbackProblem()) {
			std::cout << *problem << std::endl;
		}
	}

	void run(const Options& options) {
		const auto print = [](const std::string& text) { std::cout << text << std::endl; };
		AppServer::Events events;
		events.message = print;
		events.detail = print;
		events.keystroke = [](const std::string& name, bool sent) {
			std::cout << (sent ? "Keystroke: " : "Keystroke ignored: ") << name << std::endl;
		};
		AppServer(options.config, options.device, events).run();
	}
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
			options.config = Platform::defaultConfigPath();
		}
		if (options.listDevices) {
			listDevices();
		} else {
			run(options);
		}
		result = EXIT_SUCCESS;
	} catch (const std::exception& e) {
		Util::showError(e.what());
	}
	Util::setMessageBox(nullptr);
	return result;
}
