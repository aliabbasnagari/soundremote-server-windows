#include "Settings.h"

#include "common/Util.h"
#include "domain/Devices.h"
#include "network/NetDefines.h"

namespace Section {
	constexpr auto network{ "network" };
	constexpr auto general{ "general" };
}

namespace Setting {
	constexpr auto serverPort{ "server_port" };
	constexpr auto clientPort{ "client_port" };
	constexpr auto checkUpdates{ "check_updates" };
	constexpr auto captureDevice{ "capture_device" };
	constexpr auto keyboardPermissionToken{ "keyboard_permission_token" };
}

namespace DefaultValue {
	constexpr auto serverPort{ Net::defaultServerPort };
	constexpr auto clientPort{ Net::defaultClientPort };
	constexpr bool checkUpdates{ true };
	constexpr auto captureDevice = Devices::defaultPlaybackDeviceId;
}

Settings::Settings(const std::string& fileName): fileName_(fileName) {
	ini_ = std::make_unique<CSimpleIniCaseA>(true);
	SI_Error rc = ini_->LoadFile(fileName.c_str());
	if (rc == SI_OK) {
		checkMissingSettings();
		return;
	}
	setDefaultValues();
	ini_->SaveFile(fileName_.c_str());
}

int Settings::getServerPort() const {
	return ini_->GetLongValue(Section::network, Setting::serverPort);
}

int Settings::getClientPort() const {
	return ini_->GetLongValue(Section::network, Setting::clientPort);
}

bool Settings::getCheckUpdates() const {
	return ini_->GetBoolValue(Section::general, Setting::checkUpdates);
}

std::wstring Settings::getCaptureDevice() const {
	return Util::fromUtf8(ini_->GetValue(Section::general, Setting::captureDevice));
}

void Settings::setCheckUpdates(bool value) {
	if (ini_->GetBoolValue(Section::general, Setting::checkUpdates) == value) {
		return;
	}
	ini_->SetBoolValue(Section::general, Setting::checkUpdates, value);
	ini_->SaveFile(fileName_.c_str());
}

void Settings::setCaptureDevice(const std::wstring& deviceId) {
	const auto value = Util::toUtf8(deviceId);
	if (ini_->GetValue(Section::general, Setting::captureDevice) == value) {
		return;
	}
	ini_->SetValue(Section::general, Setting::captureDevice, value.c_str());
	ini_->SaveFile(fileName_.c_str());
}

std::string Settings::getKeyboardPermissionToken() const {
	return ini_->GetValue(Section::general, Setting::keyboardPermissionToken, "");
}

void Settings::setKeyboardPermissionToken(const std::string& token) {
	if (getKeyboardPermissionToken() == token) {
		return;
	}
	ini_->SetValue(Section::general, Setting::keyboardPermissionToken, token.c_str());
	ini_->SaveFile(fileName_.c_str());
}

void Settings::setDefaultValues() {
	ini_->SetLongValue(Section::network, Setting::serverPort, DefaultValue::serverPort);
	ini_->SetLongValue(Section::network, Setting::clientPort, DefaultValue::clientPort);
	ini_->SetBoolValue(Section::general, Setting::checkUpdates, DefaultValue::checkUpdates);
	ini_->SetValue(Section::general, Setting::captureDevice,
		Util::toUtf8(DefaultValue::captureDevice).c_str());
}

void Settings::checkMissingSettings() {
	bool saveNeeded = false;
	if (!ini_->KeyExists(Section::network, Setting::serverPort)) {
		// todo: remove eventually 
		// Migrate value from version 0.5.2 or older
		auto serverPort = ini_->GetLongValue("", Setting::serverPort, DefaultValue::serverPort);
		ini_->SetLongValue(Section::network, Setting::serverPort, serverPort);
		saveNeeded = true;
	}
	if (!ini_->KeyExists(Section::network, Setting::clientPort)) {
		// todo: remove eventually 
		// Migrate value from version 0.5.2 or older
		auto clientPort = ini_->GetLongValue("", Setting::clientPort, DefaultValue::clientPort);
		ini_->SetLongValue(Section::network, Setting::clientPort, clientPort);
		saveNeeded = true;
	}
	if (!ini_->KeyExists(Section::general, Setting::checkUpdates)) {
		ini_->SetBoolValue(Section::general, Setting::checkUpdates, DefaultValue::checkUpdates);
		saveNeeded = true;
	}
	if (!ini_->KeyExists(Section::general, Setting::captureDevice)) {
		ini_->SetValue(Section::general, Setting::captureDevice,
			Util::toUtf8(DefaultValue::captureDevice).c_str());
		saveNeeded = true;
	}
	auto keysWithoutSection = ini_->GetSectionSize("");
	if (keysWithoutSection > 0) {
		ini_->Delete("", nullptr);
		saveNeeded = true;
	}
	if (saveNeeded) {
		ini_->SaveFile(fileName_.c_str());
	}
}
