#include "X11KeystrokeInjector.h"

#include <atomic>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "domain/Keystroke.h"
#include "platform/linux/X11KeyMap.h"

// After the other headers: Xlib defines macros with common names, like None
#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>

namespace {
	struct DisplayCloser {
		void operator()(Display* display) const { XCloseDisplay(display); }
	};
	using DisplayPtr = std::unique_ptr<Display, DisplayCloser>;

	/// <summary>
	/// Connects to an X server.
	/// </summary>
	/// <returns>The connection or <c>nullptr</c> if XTest can't be used.</returns>
	DisplayPtr openDisplay(const std::string& name) {
		DisplayPtr display(XOpenDisplay(name.empty() ? nullptr : name.c_str()));
		int unused = 0;
		if (display && !XTestQueryExtension(display.get(), &unused, &unused, &unused, &unused)) {
			display.reset();
		}
		return display;
	}

	/// <summary>
	/// Records errors of an X11 connection while it exists. The default handler terminates the app.
	/// Must outlive the connection, closing it can report errors too. Errors of other connections,
	/// like the one of the GUI, go to the previous handler.
	/// </summary>
	class ErrorTrap {
	public:
		ErrorTrap() {
			failed_ = false;
			display_ = nullptr;
			previousHandler_ = XSetErrorHandler([](Display* display, XErrorEvent* event) {
				const XErrorHandler previousHandler = previousHandler_;
				if (display != display_ && previousHandler) {
					return previousHandler(display, event);
				}
				failed_ = true;
				return 0;
			});
		}
		~ErrorTrap() { XSetErrorHandler(previousHandler_); }
		ErrorTrap(const ErrorTrap&) = delete;
		ErrorTrap& operator=(const ErrorTrap&) = delete;

		void watch(Display* display) { display_ = display; }

		/// Waits until the server has processed all requests and checks for errors.
		bool failed(Display* display) const {
			XSync(display, False);
			return failed_;
		}
	private:
		// Static because the handler can't have a context
		inline static std::atomic<XErrorHandler> previousHandler_ = nullptr;
		inline static std::atomic<Display*> display_ = nullptr;
		inline static std::atomic_bool failed_ = false;
	};

	/// <summary>
	/// Finds the key that produces the symbol without Shift: in the active layout, then in the
	/// other configured ones, then by its place on a US keyboard.
	/// </summary>
	/// <returns>Keycode or 0 if there is no such key.</returns>
	unsigned int findKeycode(Display* display, int activeLayout, const X11KeyMap::Key& key) {
		int minKeycode = 0;
		int maxKeycode = 0;
		XDisplayKeycodes(display, &minKeycode, &maxKeycode);
		const auto findInLayout = [&](int layout) -> unsigned int {
			for (int keycode = minKeycode; keycode <= maxKeycode; ++keycode) {
				if (XkbKeycodeToKeysym(display, static_cast<KeyCode>(keycode), layout, 0)
					== key.keysym) {
					return static_cast<unsigned int>(keycode);
				}
			}
			return 0;
		};
		if (const auto keycode = findInLayout(activeLayout)) { return keycode; }
		for (int layout = 0; layout < XkbNumKbdGroups; ++layout) {
			if (layout == activeLayout) { continue; }
			if (const auto keycode = findInLayout(layout)) { return keycode; }
		}
		return key.usKeycode;
	}
}

X11KeystrokeInjector::X11KeystrokeInjector(std::string displayName)
	: displayName_(std::move(displayName)) {
}

bool X11KeystrokeInjector::isAvailable() const {
	return openDisplay(displayName_) != nullptr;
}

bool X11KeystrokeInjector::send(const Keystroke& keystroke) {
	ErrorTrap errorTrap;
	const auto connection = openDisplay(displayName_);
	if (!connection) { return false; }
	auto* display = connection.get();
	errorTrap.watch(display);

	XkbStateRec state{};
	XkbGetState(display, XkbUseCoreKbd, &state);

	auto vkCodes = keystroke.modKeys();
	vkCodes.push_back(keystroke.key());
	std::vector<unsigned int> keycodes;
	bool needsNumLock = false;
	for (const int vkCode : vkCodes) {
		const auto key = X11KeyMap::find(vkCode);
		const auto keycode = key ? findKeycode(display, state.group, *key) : 0;
		if (keycode == 0) { return false; }
		keycodes.push_back(keycode);
		needsNumLock = needsNumLock || key->needsNumLock;
	}

	const auto numLock = XkbKeysymToModifiers(display, XK_Num_Lock);
	const bool toggleNumLock = needsNumLock && (state.locked_mods & numLock) == 0;
	if (toggleNumLock) {
		XkbLockModifiers(display, XkbUseCoreKbd, numLock, numLock);
	}
	for (const auto keycode : keycodes) {
		XTestFakeKeyEvent(display, keycode, True, CurrentTime);
	}
	for (auto keycode = keycodes.rbegin(); keycode != keycodes.rend(); ++keycode) {
		XTestFakeKeyEvent(display, *keycode, False, CurrentTime);
	}
	if (toggleNumLock) {
		XkbLockModifiers(display, XkbUseCoreKbd, numLock, 0);
	}
	return !errorTrap.failed(display);
}
