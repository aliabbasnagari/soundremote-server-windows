#pragma once

#include <string_view>

enum class DesktopSession {
	/// No graphical session, e.g. a remote shell.
	none,
	x11,
	wayland
};

/// <summary>
/// Detects the type of the desktop session from the values of environment variables, which are
/// <c>nullptr</c> if not set.
/// </summary>
/// <param name="sessionType">XDG_SESSION_TYPE</param>
/// <param name="waylandDisplay">WAYLAND_DISPLAY</param>
/// <param name="display">DISPLAY. Wayland sessions set it too, for X11 apps.</param>
inline DesktopSession detectDesktopSession(const char* sessionType, const char* waylandDisplay,
	const char* display) {
	const auto value = [](const char* text) { return std::string_view(text ? text : ""); };
	const auto type = value(sessionType);
	if (type == "wayland" || (type != "x11" && !value(waylandDisplay).empty())) {
		return DesktopSession::wayland;
	}
	return value(display).empty() ? DesktopSession::none : DesktopSession::x11;
}
