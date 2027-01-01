#pragma once

#include <regex>
#include <string>

#include "portable/IMessageBox.h"

enum class ErrorCode {
    REMOVE_CAPTURE_PIPE_CLIENTS_LISTENER = 1,
};

struct Util {
    enum class Endian {
        Big,
        Little
    };

    static void setMainWindow(void* mainWindowHWND);

    /// <summary>
    /// Sets the message box implementation used by showError, showErrorW and showInfo.
    /// Passing nullptr restores the platform default: Win32 message boxes on Windows,
    /// a no-op on other platforms (until Phase 5 wires UI-framework dialogs).
    /// </summary>
    static void setMessageBox(IMessageBox* messageBox);

    /// <summary>
    /// Shows an error message box with the given text.
    /// </summary>
    /// <param name="text">- message to show</param>
    static void showError(const std::string& text);

    /// <summary>
    /// Shows an error message box with the given text.
    /// </summary>
    /// <param name="text">- message to show</param>
    static void showErrorW(const std::wstring& text);

    /// <summary>
    /// Shows an informational message box with the given text and caption.
    /// </summary>
    /// <param name="text">- message to show</param>
    /// <param name="caption">- message box caption</param>
    static void showInfo(const std::wstring& text, const std::wstring& caption);

    /// <summary>
    /// Makes a text describing the origin of an error and the error itself.
    /// </summary>
    /// <param name="where">- error origin</param>
    /// <param name="what">- error explanation</param>
    /// <returns>error message</returns>
    static std::string makeAppErrorText(const std::string& where, const std::string& what);

    /// <summary>
    /// Makes a text for a fatal error with <c>ErrorCode</c>.
    /// </summary>
    /// <param name="ec">error code</param>
    /// <returns>error message</returns>
    static std::string makeFatalErrorText(ErrorCode ec);

    /// <summary>
    /// Converts a wide string (UTF-16 on Windows, UTF-32 elsewhere) to UTF-8. Invalid code units
    /// are replaced with U+FFFD.
    /// </summary>
    static std::string toUtf8(const std::wstring& text);

    /// <summary>
    /// Converts UTF-8 to a wide string (UTF-16 on Windows, UTF-32 elsewhere). Invalid bytes are
    /// replaced with U+FFFD.
    /// </summary>
    static std::wstring fromUtf8(const std::string& text);

    /// <summary>
    /// Compares two versions. Versions must have at least 3 numeric parts divided by a "."
    /// and an optional 4th numeric part.
    /// If one of the versions has a text suffix, it is considered smaller:
    /// "1.0.0-beta" &lt; "1.0.0".
    /// No distinction is made between text suffixes: "1.0.0-alpha03" = "1.0.0-rc01".
    /// </summary>
    /// <param name="current">current version</param>
    /// <param name="latest">latest release version</param>
    /// <returns>
    /// 1 if latest is newer, 0 if not, negative number if there was error parsing versions.
    /// </returns>
    static int isNewerVersion(const std::string& current, const std::string& latest);

private:
    static IMessageBox* messageBox_;
    static const std::regex versionRegex_;
};

//template <typename T, auto fn>
//struct Deleter {
//	void operator()(T* ptr) {
//		fn(ptr);
//	}
//};
