#include "pch.h"

#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "domain/Keystroke.h"
#include "platform/linux/DesktopSession.h"
#include "platform/linux/X11KeyMap.h"
#include "platform/linux/X11KeystrokeInjector.h"

// After the other headers because of its macros
#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

namespace {
	constexpr int WIN = 1;
	constexpr int CTRL = (1 << 1);
	constexpr int SHIFT = (1 << 2);
	constexpr int ALT = (1 << 3);

	// Every key of the Android client, see Keys.kt there
	std::vector<int> clientKeys() {
		std::vector<int> keys{
			0xB3, 0xB0, 0xB1, 0xB2, 0xAD, 0xAE, 0xAF,
			0xC0, 0xBD, 0xBB, 0xDB, 0xDD, 0xBA, 0xDE, 0xDC, 0xBC, 0xBE, 0xBF,
			0x09, 0x20, 0x08, 0x0D, 0x14, 0x1B, 0x2C, 0x91, 0x13,
			0x2D, 0x2E, 0x24, 0x23, 0x21, 0x22, 0x26, 0x25, 0x27, 0x28,
			0x6A, 0x6B, 0x6D, 0x6E, 0x6F, 0x90
		};
		for (int key = '0'; key <= '9'; ++key) { keys.push_back(key); }
		for (int key = 'A'; key <= 'Z'; ++key) { keys.push_back(key); }
		for (int key = 0x60; key <= 0x69; ++key) { keys.push_back(key); }
		for (int key = 0x70; key <= 0x7B; ++key) { keys.push_back(key); }
		return keys;
	}

	TEST(DesktopSessionTest, DetectsSession) {
		using enum DesktopSession;
		EXPECT_EQ(detectDesktopSession("x11", nullptr, ":0"), x11);
		EXPECT_EQ(detectDesktopSession(nullptr, nullptr, ":0"), x11);
		// Wayland sessions set DISPLAY too
		EXPECT_EQ(detectDesktopSession("wayland", "wayland-0", ":0"), wayland);
		EXPECT_EQ(detectDesktopSession(nullptr, "wayland-0", ":0"), wayland);
		EXPECT_EQ(detectDesktopSession("tty", nullptr, nullptr), none);
		EXPECT_EQ(detectDesktopSession("x11", nullptr, ""), none);
	}

	TEST(X11KeyMapTest, FindsSymbols) {
		EXPECT_EQ(X11KeyMap::find('A')->keysym, KeySym{ XK_a });
		EXPECT_EQ(X11KeyMap::find('0')->keysym, KeySym{ XK_0 });
		EXPECT_EQ(X11KeyMap::find(0xDE)->keysym, KeySym{ XK_apostrophe });
		EXPECT_EQ(X11KeyMap::find(0x69)->keysym, KeySym{ XK_KP_9 });
		EXPECT_EQ(X11KeyMap::find(0x7B)->keysym, KeySym{ XK_F12 });
		EXPECT_EQ(X11KeyMap::find(0xB3)->keysym, KeySym{ XF86XK_AudioPlay });
	}

	TEST(X11KeyMapTest, UnknownKey) {
		EXPECT_FALSE(X11KeyMap::find(0));
		EXPECT_FALSE(X11KeyMap::find(0xFF));
	}

	// Presses keys on the X server in SOUNDREMOTE_TEST_DISPLAY and checks what a window there gets.
	// Skipped if it isn't set, so that running the tests doesn't type into the user's desktop.
	class X11KeystrokeInjectorTest : public testing::Test {
	protected:
		struct Event {
			KeySym keysym;
			bool pressed;
			unsigned int modifiers;
			bool operator==(const Event&) const = default;
		};

		void SetUp() override {
			const char* name = std::getenv("SOUNDREMOTE_TEST_DISPLAY");
			if (!name) { GTEST_SKIP() << "SOUNDREMOTE_TEST_DISPLAY is not set"; }
			display_ = XOpenDisplay(name);
			ASSERT_TRUE(display_);
			injector_ = std::make_unique<X11KeystrokeInjector>(name);
			ASSERT_TRUE(injector_->isAvailable());

			XSetWindowAttributes attributes{};
			attributes.override_redirect = True;
			attributes.event_mask = KeyPressMask | KeyReleaseMask | StructureNotifyMask;
			window_ = XCreateWindow(display_, DefaultRootWindow(display_), 0, 0, 10, 10, 0,
				CopyFromParent, InputOutput, CopyFromParent, CWOverrideRedirect | CWEventMask,
				&attributes);
			XMapWindow(display_, window_);
			XEvent event;
			XWindowEvent(display_, window_, StructureNotifyMask, &event);
			XSetInputFocus(display_, window_, RevertToNone, CurrentTime);
			lockNumLock(false);
		}

		void TearDown() override {
			if (display_) { XCloseDisplay(display_); }
		}

		void lockNumLock(bool locked) {
			const auto numLock = XkbKeysymToModifiers(display_, XK_Num_Lock);
			XkbLockModifiers(display_, XkbUseCoreKbd, numLock, locked ? numLock : 0);
			XSync(display_, False);
		}

		unsigned int lockedModifiers() {
			XkbStateRec state{};
			XkbGetState(display_, XkbUseCoreKbd, &state);
			return state.locked_mods;
		}

		std::vector<Event> send(int key, int mods) {
			EXPECT_TRUE(injector_->send(Keystroke(key, mods))) << "key " << key;
			XSync(display_, False);
			std::vector<Event> events;
			while (XPending(display_) > 0) {
				XEvent event;
				XNextEvent(display_, &event);
				if (event.type == MappingNotify) { XRefreshKeyboardMapping(&event.xmapping); }
				if (event.type != KeyPress && event.type != KeyRelease) { continue; }
				KeySym keysym = NoSymbol;
				XLookupString(&event.xkey, nullptr, 0, &keysym, nullptr);
				events.push_back({ keysym, event.type == KeyPress, event.xkey.state });
			}
			return events;
		}

		Display* display_ = nullptr;
		Window window_ = 0;
		std::unique_ptr<X11KeystrokeInjector> injector_;
	};

	TEST_F(X11KeystrokeInjectorTest, SendsEveryClientKey) {
		for (const int key : clientKeys()) {
			const auto events = send(key, 0);

			ASSERT_EQ(events.size(), 2u) << "key " << key;
			const auto expected = X11KeyMap::find(key)->keysym;
			EXPECT_TRUE(events[0].pressed) << "key " << key;
			EXPECT_FALSE(events[1].pressed) << "key " << key;
			// Caps Lock and Num Lock are keys too, switch them back off
			if (key == 0x14 || key == 0x90) { send(key, 0); }
			EXPECT_EQ(events[0].keysym, expected) << "key " << key;
		}
		EXPECT_EQ(lockedModifiers(), 0u);
	}

	TEST_F(X11KeystrokeInjectorTest, PressesModifiersAroundTheKey) {
		const auto events = send('W', WIN | CTRL | SHIFT | ALT);

		ASSERT_EQ(events.size(), 10u);
		const auto superMask = XkbKeysymToModifiers(display_, XK_Super_L);
		const auto allMods = superMask | ControlMask | ShiftMask | Mod1Mask;
		EXPECT_EQ(events[0], (Event{ XK_Super_L, true, 0 }));
		EXPECT_EQ(events[1].modifiers, superMask);
		EXPECT_EQ(events[4], (Event{ XK_W, true, allMods }));
		EXPECT_EQ(events[5], (Event{ XK_W, false, allMods }));
		EXPECT_EQ(events[9].keysym, KeySym{ XK_Super_L });
		EXPECT_FALSE(events[9].pressed);
		// Nothing is left pressed
		XkbStateRec state{};
		XkbGetState(display_, XkbUseCoreKbd, &state);
		EXPECT_EQ(state.mods, 0);
	}

	TEST_F(X11KeystrokeInjectorTest, NumpadDigitsKeepNumLockState) {
		EXPECT_EQ(send(0x65, 0)[0].keysym, KeySym{ XK_KP_5 });
		EXPECT_EQ(lockedModifiers(), 0u);

		lockNumLock(true);
		EXPECT_EQ(send(0x65, 0)[0].keysym, KeySym{ XK_KP_5 });
		EXPECT_EQ(lockedModifiers(), XkbKeysymToModifiers(display_, XK_Num_Lock));
		lockNumLock(false);
	}

	TEST_F(X11KeystrokeInjectorTest, RejectsUnknownKey) {
		EXPECT_FALSE(injector_->send(Keystroke(0xFF, CTRL)));
	}

	TEST(X11KeystrokeInjectorNoServerTest, IsNotAvailable) {
		X11KeystrokeInjector injector(":9876");

		EXPECT_FALSE(injector.isAvailable());
		EXPECT_FALSE(injector.send(Keystroke('A', 0)));
	}
}
