#pragma once

#include <string>

/// <summary>
/// Message boxes. Win32 implementation until Phase 5 replaces it with the UI
/// framework's dialogs.
/// </summary>
struct IMessageBox {
	virtual ~IMessageBox() = default;

	/// <summary>
	/// Shows an error message box with the given text.
	/// </summary>
	virtual void showError(const std::wstring& text) = 0;

	/// <summary>
	/// Shows an informational message box with the given text and caption.
	/// </summary>
	virtual void showInfo(const std::wstring& text, const std::wstring& caption) = 0;
};