#pragma once

#include <memory>
#include <string>

// Only the UTF-8 version is used, without this SimpleIni needs a conversion library outside Windows
#ifndef SI_NO_CONVERSION
#define SI_NO_CONVERSION
#endif
#include <SimpleIni.h>

class Settings {
public:
	Settings(const std::string& fileName);
	int getServerPort() const;
	int getClientPort() const;
	bool getCheckUpdates() const;
	std::wstring getCaptureDevice() const;
	/// <summary>
	/// Updates the 'check_updates' preference and modifies the file only if the
	/// new value is different from the current one.
	/// </summary>
	/// <param name="value">- to check for updates on startup</param>
	void setCheckUpdates(bool value);
	/// <summary>
	/// Updates the 'capture_device' preference and modifies the file only if the
	/// new value is different from the current one.
	/// </summary>
	/// <param name="deviceId">- device ID</param>
	void setCaptureDevice(const std::wstring& deviceId);
	/// <summary>
	/// Token of the permission to control the keyboard that the user gave on a Linux Wayland
	/// desktop. Empty if there is none.
	/// </summary>
	std::string getKeyboardPermissionToken() const;
	void setKeyboardPermissionToken(const std::string& token);

private:
	std::string fileName_;
	std::unique_ptr<CSimpleIniCaseA> ini_;

	void setDefaultValues();
	void checkMissingSettings();
};
