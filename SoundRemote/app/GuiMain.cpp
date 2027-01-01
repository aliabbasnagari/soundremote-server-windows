#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <list>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <wx/app.h>
#include <wx/cmdline.h>
#include <wx/msgdlg.h>

#include "app/AppServer.h"
#include "app/Platform.h"
#include "common/Util.h"
#include "network/NetUtil.h"
#include "portable/IMessageBox.h"
#include "ui/wx/MainWindow.h"

namespace {
	/// <summary>
	/// Shows messages of the server, which come from its thread. It continues after these errors,
	/// e.g. a device was unplugged, so they don't need a dialog.
	/// </summary>
	class WindowMessageBox final : public IMessageBox {
	public:
		explicit WindowMessageBox(MainWindow& window) : window_(window) {}
		void showError(const std::wstring& text) override {
			window_.CallAfter([this, text = "Error: " + Util::toUtf8(text)]() {
				window_.addActivity(text);
			});
		}
		void showInfo(const std::wstring& text, const std::wstring& caption) override {
			window_.CallAfter([this, text = Util::toUtf8(caption + L": " + text)]() {
				window_.addActivity(text);
			});
		}
	private:
		MainWindow& window_;
	};

	/// <summary>
	/// The server runs on its own thread and talks to the window with <c>CallAfter</c>.
	/// </summary>
	class GuiApp final : public wxApp {
	public:
		GuiApp() {
			SetAppName("SoundRemote-gui");
			SetAppDisplayName("SoundRemote");
		}

		void OnInitCmdLine(wxCmdLineParser& parser) override {
			wxApp::OnInitCmdLine(parser);
			parser.AddLongOption("config",
				wxString("settings file, by default ") + Platform::defaultConfigDescription());
		}

		bool OnCmdLineParsed(wxCmdLineParser& parser) override {
			wxString config;
			if (parser.Found("config", &config)) { config_ = config.utf8_string(); }
			return wxApp::OnCmdLineParsed(parser);
		}

		bool OnInit() override {
			if (!wxApp::OnInit()) { return false; }
			try {
				if (config_.empty()) { config_ = Platform::defaultConfigPath(); }
				server_ = std::make_unique<AppServer>(config_, std::nullopt, serverEvents());
			} catch (const std::exception& e) {
				wxMessageBox(wxString::FromUTF8(e.what()), "SoundRemote", wxOK | wxICON_ERROR);
				return false;
			}
			window_ = new MainWindow({
				[this](int deviceKey) { server_->selectDevice(deviceKey); },
				[this](bool muted) { server_->setMuted(muted); },
				[]() {
					const auto addresses = Net::getLocalAddresses();
					return std::vector<std::wstring>(addresses.begin(), addresses.end());
				},
				[this]() { stopServer(); }
			});
			messageBox_ = std::make_unique<WindowMessageBox>(*window_);
			Util::setMessageBox(messageBox_.get());
			window_->Show();
			serverThread_ = std::thread([this]() { runServer(); });
			return true;
		}

		int OnRun() override {
			const int result = wxApp::OnRun();
			return result == EXIT_SUCCESS ? exitCode_ : result;
		}

	private:
		// Called on the server thread, which only runs while the window exists
		AppServer::Events serverEvents() {
			AppServer::Events events;
			events.message = [this](const std::string& text) {
				window_->CallAfter([this, text]() { window_->addActivity(text); });
			};
			events.keystroke = [this](const std::string& name, bool sent) {
				window_->CallAfter([this, text = sent ? name : name + " (ignored)"]() {
					window_->addActivity(text);
				});
			};
			events.deviceList = [this](const std::list<DeviceUIState>& devices,
				std::optional<int> key) {
				window_->CallAfter([this, devices, key]() { window_->setDevices(devices, key); });
			};
			events.deviceKey = [this](std::optional<int> key) {
				window_->CallAfter([this, key]() { window_->setSelectedDevice(key); });
			};
			events.clients = [this](const std::set<std::string>& addresses) {
				window_->CallAfter([this, addresses]() { window_->setClients(addresses); });
			};
			events.peak = [this](float peak) {
				window_->CallAfter([this, peak]() { window_->setPeak(peak); });
			};
			return events;
		}

		void runServer() {
			std::string error;
			try {
				server_->run();
			} catch (const std::exception& e) {
				error = e.what();
			}
			window_->CallAfter([this, error]() {
				if (!error.empty()) {
					exitCode_ = EXIT_FAILURE;
					window_->showError(error);
				}
				window_->Close();
			});
		}

		void stopServer() {
			server_->stop();
			if (serverThread_.joinable()) { serverThread_.join(); }
			Util::setMessageBox(nullptr);
			server_.reset();
		}

		std::filesystem::path config_;
		std::unique_ptr<AppServer> server_;
		std::thread serverThread_;
		MainWindow* window_ = nullptr;	// Owned by wxWidgets
		std::unique_ptr<WindowMessageBox> messageBox_;
		int exitCode_ = EXIT_SUCCESS;
	};
}

wxIMPLEMENT_APP_NO_MAIN(GuiApp);

int main(int argc, char* argv[]) {
#ifndef __APPLE__
	const auto isSet = [](const char* name) {
		const char* value = std::getenv(name);
		return value && *value;
	};
	if (!isSet("DISPLAY") && !isSet("WAYLAND_DISPLAY")) {
		std::cerr << "There is no desktop session. Use SoundRemote, the version for the terminal."
			<< std::endl;
		return EXIT_FAILURE;
	}
#endif
	return wxEntry(argc, argv);
}
