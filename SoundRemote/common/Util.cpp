#include "Util.h"

#include <cstddef>
#include <cstdint>
#include <sstream>
#include <stdexcept>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace {
	constexpr uint32_t replacementCharacter = 0xFFFD;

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

std::string Util::toUtf8(const std::wstring& text) {
	std::string result;
	result.reserve(text.size());
	for (size_t i = 0; i < text.size(); ++i) {
		auto codePoint = static_cast<uint32_t>(text[i]);
		if constexpr (sizeof(wchar_t) == 2) {
			const bool highSurrogate = codePoint >= 0xD800 && codePoint <= 0xDBFF;
			if (highSurrogate && i + 1 < text.size()) {
				const auto low = static_cast<uint32_t>(text[i + 1]);
				if (low >= 0xDC00 && low <= 0xDFFF) {
					codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
					++i;
				}
			}
		}
		if (codePoint > 0x10FFFF || (codePoint >= 0xD800 && codePoint <= 0xDFFF)) {
			codePoint = replacementCharacter;
		}
		if (codePoint < 0x80) {
			result.push_back(static_cast<char>(codePoint));
		} else if (codePoint < 0x800) {
			result.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
			result.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
		} else if (codePoint < 0x10000) {
			result.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
			result.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
			result.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
		} else {
			result.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
			result.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
			result.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
			result.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
		}
	}
	return result;
}

std::wstring Util::fromUtf8(const std::string& text) {
	std::wstring result;
	result.reserve(text.size());
	for (size_t i = 0; i < text.size();) {
		const auto lead = static_cast<unsigned char>(text[i]);
		size_t length = 1;
		uint32_t codePoint = lead;
		uint32_t smallest = 0;
		if (lead >= 0xF0 && lead <= 0xF4) {
			length = 4; codePoint = lead & 0x07; smallest = 0x10000;
		} else if (lead >= 0xE0 && lead < 0xF0) {
			length = 3; codePoint = lead & 0x0F; smallest = 0x800;
		} else if (lead >= 0xC2 && lead < 0xE0) {
			length = 2; codePoint = lead & 0x1F; smallest = 0x80;
		} else if (lead >= 0x80) {
			codePoint = replacementCharacter;
		}
		bool valid = i + length <= text.size();
		for (size_t j = 1; valid && j < length; ++j) {
			const auto next = static_cast<unsigned char>(text[i + j]);
			valid = (next & 0xC0) == 0x80;
			codePoint = (codePoint << 6) | (next & 0x3F);
		}
		valid = valid && codePoint >= smallest && codePoint <= 0x10FFFF
			&& !(codePoint >= 0xD800 && codePoint <= 0xDFFF);
		if (!valid) {
			codePoint = replacementCharacter;
			length = 1;
		}
		if (sizeof(wchar_t) == 2 && codePoint >= 0x10000) {
			result.push_back(static_cast<wchar_t>(0xD800 + ((codePoint - 0x10000) >> 10)));
			result.push_back(static_cast<wchar_t>(0xDC00 + ((codePoint - 0x10000) & 0x3FF)));
		} else {
			result.push_back(static_cast<wchar_t>(codePoint));
		}
		i += length;
	}
	return result;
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
