#include "Util.h"

#include <sstream>
#include <stdexcept>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace {
#ifdef _WIN32
	class Win32MessageBox final : public IMessageBox {
	public:
		void setOwner(void* mainWindowHWND) {
			owner_ = reinterpret_cast<HWND>(mainWindowHWND);
		}

		void showError(const std::wstring& text) override {
			MessageBoxW(owner_, text.c_str(), L"Error", MB_ICONERROR | MB_OK);
		}

		void showInfo(const std::wstring& text, const std::wstring& caption) override {
			MessageBoxW(owner_, text.c_str(), caption.c_str(), MB_ICONINFORMATION | MB_OK);
		}

	private:
		HWND owner_ = nullptr;
	};

	Win32MessageBox win32MessageBox;

	IMessageBox* const platformMessageBox = &win32MessageBox;
#else
	struct NoOpMessageBox final : public IMessageBox {
		void showError(const std::wstring&) override { }
		void showInfo(const std::wstring&, const std::wstring&) override { }
	};

	NoOpMessageBox noOpMessageBox;

	IMessageBox* const platformMessageBox = &noOpMessageBox;
#endif
}

IMessageBox* Util::messageBox_ = platformMessageBox;

const std::regex Util::versionRegex_{ "(\\d+)\\.(\\d+)\\.(\\d+)\\.?(\\d+)?" };

void Util::setMainWindow(void* mainWindowHWND) {
#ifdef _WIN32
	win32MessageBox.setOwner(mainWindowHWND);
#else
	(void)mainWindowHWND;
#endif
}

void Util::setMessageBox(IMessageBox* messageBox) {
	messageBox_ = messageBox != nullptr ? messageBox : platformMessageBox;
}

void Util::showError(const std::string& text) {
#ifdef _WIN32
	// Preserve the ANSI behavior of the original MessageBoxA-based implementation.
	const int length = MultiByteToWideChar(CP_ACP, 0, text.c_str(), -1, nullptr, 0);
	std::wstring wide;
	if (length > 1) {
		wide.resize(static_cast<size_t>(length - 1));
		MultiByteToWideChar(CP_ACP, 0, text.c_str(), -1, wide.data(), length);
	}
	messageBox_->showError(wide);
#else
	std::wstring wide;
	wide.reserve(text.size());
	for (const char c : text) {
		wide.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
	}
	messageBox_->showError(wide);
#endif
}

void Util::showErrorW(const std::wstring& text) {
	messageBox_->showError(text);
}

void Util::showInfo(const std::wstring& text, const std::wstring& caption) {
	messageBox_->showInfo(text, caption);
}

std::string Util::makeAppErrorText(const std::string& where, const std::string& what) {
    return where + ": " + what;
}

std::string Util::makeFatalErrorText(ErrorCode ec) {
    std::ostringstream ss;
    ss << "Fatal error: " << static_cast<int>(ec);
    return ss.str();
}

int Util::isNewerVersion(const std::string& current, const std::string& latest) {
    std::smatch currentMatch;
    if (!std::regex_search(current, currentMatch, versionRegex_)) {
        return 0 - 1;
    }
    std::smatch latestMatch;
    if (!std::regex_search(latest, latestMatch, versionRegex_)) {
        return 0-2;
    }
    for (int i = 1; i < currentMatch.size(); ++i) {
        // If the one version is shorter, i.e. 1.2.3 and 1.2.3.4
        if (!(currentMatch[i].matched && latestMatch[i].matched)) {
            if (currentMatch[i].matched) {
                return 0;
            } else {
                return 1;
            }
        }
        unsigned long curV = 0, latestV = 0;
        try {
            curV = std::stoul(currentMatch[i].str());
            latestV = std::stoul(latestMatch[i].str());
        } catch (...) {
            return -3;
        }
        if (curV < latestV) {
            return 1;
        } else if (latestV < curV) {
            return 0;
        }
    }
    if (currentMatch.suffix().length() != 0 && latestMatch.suffix().length() == 0) {
        return 1;
    }
    return 0;
}
