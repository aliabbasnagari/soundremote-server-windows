#pragma once

#include <functional>
#include <list>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <wx/frame.h>

#include "ui/DeviceUIState.h"

class wxBitmapToggleButton;
class wxChoice;
class wxDialog;
class wxGauge;
class wxTextCtrl;

/// <summary>
/// Main window of the wxWidgets user interface. Has the same controls as the Windows one. Knows
/// nothing about the server. Everything must be called on the GUI thread, use <c>CallAfter</c>
/// from the others.
/// </summary>
class MainWindow final : public wxFrame {
public:
	/// What the user does in the window.
	struct Actions {
		std::function<void(int deviceKey)> selectDevice;
		std::function<void(bool muted)> setMuted;
		/// Gets the addresses to show.
		std::function<std::vector<std::wstring>()> getAddresses;
		/// The window is about to be destroyed. Nothing may use it after this returns.
		std::function<void()> close;
	};

	explicit MainWindow(Actions actions);

	/// <param name="key">Key of the selected device, empty to select nothing.</param>
	void setDevices(const std::list<DeviceUIState>& devices, std::optional<int> key);
	void setSelectedDevice(std::optional<int> key);
	void setClients(const std::set<std::string>& addresses);
	/// Adds a line with the current time to the activity list.
	void addActivity(const std::string& text);
	/// <param name="peak">Audio level, 0.0 to 1.0.</param>
	void setPeak(float peak);
	/// Shows an error and waits until the user closes it.
	void showError(const std::string& text);

private:
	void createMenu();
	void createControls();
	void updateMuteButton();
	void onClose(wxCloseEvent& event);
	void showAddresses();
	/// Shows a dialog and waits until it is closed.
	void showText(const wxString& title, const wxString& text, const wxString& iconId = {},
		bool canCopy = false);
	void showAbout();

	const Actions actions_;
	wxChoice* devices_ = nullptr;
	wxTextCtrl* clients_ = nullptr;
	wxTextCtrl* activity_ = nullptr;
	wxGauge* peak_ = nullptr;
	wxBitmapToggleButton* mute_ = nullptr;
	/// Keys of the items of the device list
	std::vector<int> deviceKeys_;
	/// Open dialogs, the last one is on top. They have to end before the window is destroyed.
	std::vector<wxDialog*> dialogs_;
	bool closeWhenDialogsEnd_ = false;
	bool closed_ = false;
};
