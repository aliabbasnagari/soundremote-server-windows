#include "MacKeystrokeInjector.h"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/hidsystem/IOHIDLib.h>
#include <IOKit/hidsystem/IOHIDParameter.h>
#include <IOKit/hidsystem/IOLLEvent.h>
#include <pthread.h>

#include <memory>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

#include "domain/Keystroke.h"
#include "platform/macos/MacKeyMap.h"

namespace {
	struct Releaser {
		void operator()(CFTypeRef object) const { CFRelease(object); }
	};
	template<typename Ref>
	using Owned = std::unique_ptr<std::remove_pointer_t<Ref>, Releaser>;

	CGEventFlags flagOf(int vkCode) {
		switch (vkCode) {
		case 0x10: case 0xA0: case 0xA1: return kCGEventFlagMaskShift;
		case 0x11: case 0xA2: case 0xA3: return kCGEventFlagMaskControl;
		case 0x12: case 0xA4: case 0xA5: return kCGEventFlagMaskAlternate;
		case 0x5B: case 0x5C: return kCGEventFlagMaskCommand;
		default: return 0;
		}
	}

	/// <summary>
	/// Finds the key that types a symbol in the current layout without modifiers. Must be called
	/// on the main thread.
	/// </summary>
	std::optional<CGKeyCode> findInLayout(char symbol) {
		const Owned<TISInputSourceRef> source(TISCopyCurrentKeyboardLayoutInputSource());
		if (!source) { return std::nullopt; }
		const auto data = static_cast<CFDataRef>(
			TISGetInputSourceProperty(source.get(), kTISPropertyUnicodeKeyLayoutData));
		if (!data) { return std::nullopt; }
		const auto* layout = reinterpret_cast<const UCKeyboardLayout*>(CFDataGetBytePtr(data));
		// The numpad comes after these, and it has digits too
		for (CGKeyCode code = 0; code < MacKeyMap::usSymbols.size(); ++code) {
			UInt32 deadKeyState = 0;
			UniChar text[4] = {};
			UniCharCount length = 0;
			const auto status = UCKeyTranslate(layout, code, kUCKeyActionDisplay, 0, LMGetKbdType(),
				kUCKeyTranslateNoDeadKeysMask, &deadKeyState, 4, &length, text);
			if (noErr == status && 1 == length && text[0] == static_cast<UniChar>(symbol)) {
				return code;
			}
		}
		return std::nullopt;
	}

	void postKey(CGEventSourceRef source, CGKeyCode code, bool down, CGEventFlags modifiers) {
		const Owned<CGEventRef> event(CGEventCreateKeyboardEvent(source, code, down));
		if (!event) { return; }
		// Some keys, like arrows, have their own flags
		CGEventSetFlags(event.get(), CGEventGetFlags(event.get()) | modifiers);
		CGEventPost(kCGHIDEventTap, event.get());
	}

	void postMediaKey(int keyType, bool down, CGEventFlags modifiers) {
		const int state = down ? NX_KEYDOWN : NX_KEYUP;
		NSEvent* event = [NSEvent otherEventWithType:NSEventTypeSystemDefined
			location:NSZeroPoint
			modifierFlags:static_cast<NSEventModifierFlags>(modifiers | (state << 8))
			timestamp:0
			windowNumber:0
			context:nil
			subtype:NX_SUBTYPE_AUX_CONTROL_BUTTONS
			data1:(keyType << 16) | (state << 8)
			data2:-1];
		if (event.CGEvent) { CGEventPost(kCGHIDEventTap, event.CGEvent); }
	}

	void toggleCapsLock() {
		const io_service_t service = IOServiceGetMatchingService(kIOMainPortDefault,
			IOServiceMatching(kIOHIDSystemClass));
		if (!service) { return; }
		io_connect_t connection = 0;
		const auto result = IOServiceOpen(service, mach_task_self(), kIOHIDParamConnectType,
			&connection);
		IOObjectRelease(service);
		if (result != KERN_SUCCESS) { return; }
		bool isOn = false;
		if (IOHIDGetModifierLockState(connection, kIOHIDCapsLockState, &isOn) == KERN_SUCCESS) {
			IOHIDSetModifierLockState(connection, kIOHIDCapsLockState, !isOn);
		}
		IOServiceClose(connection);
	}

	/// Presses and releases the keys. Must be called on the main thread.
	void press(const MacKeyMap::Key& key, CGEventFlags ownFlag, const std::vector<int>& modifiers) {
		if (MacKeyMap::KeyType::capsLock == key.type) {
			toggleCapsLock();
			return;
		}
		// A separate state, so that the keys pressed on the keyboard now don't matter
		const Owned<CGEventSourceRef> source(CGEventSourceCreate(kCGEventSourceStatePrivate));
		CGEventFlags flags = 0;
		for (const int modifier : modifiers) {
			flags |= flagOf(modifier);
			postKey(source.get(), MacKeyMap::find(modifier)->code, true, flags);
		}
		if (MacKeyMap::KeyType::media == key.type) {
			postMediaKey(key.code, true, flags);
			postMediaKey(key.code, false, flags);
		} else {
			CGKeyCode code = key.code;
			if (key.symbol) { code = findInLayout(key.symbol).value_or(code); }
			postKey(source.get(), code, true, flags | ownFlag);
			postKey(source.get(), code, false, flags);
		}
		for (auto it = modifiers.rbegin(); it != modifiers.rend(); ++it) {
			flags &= ~flagOf(*it);
			postKey(source.get(), MacKeyMap::find(*it)->code, false, flags);
		}
	}
}

MacKeystrokeInjector::MacKeystrokeInjector(std::function<void(const std::string& text)> report)
	: report_(std::move(report)) {
}

bool MacKeystrokeInjector::send(const Keystroke& keystroke) {
	const auto key = MacKeyMap::find(keystroke.key());
	if (!key || !isAllowed()) { return false; }
	const auto ownFlag = flagOf(keystroke.key());
	const auto modifiers = keystroke.modKeys();
	// The keyboard layout can only be read on the main thread
	if (pthread_main_np()) {
		@autoreleasepool {
			press(*key, ownFlag, modifiers);
		}
	} else {
		// Not waiting: the main thread waits for this one when the app exits
		const auto pressedKey = *key;
		dispatch_async(dispatch_get_main_queue(), ^{
			press(pressedKey, ownFlag, modifiers);
		});
	}
	return true;
}

bool MacKeystrokeInjector::isAllowed() {
	if (AXIsProcessTrusted()) { return true; }
	if (!permissionRequested_) {
		permissionRequested_ = true;
		NSDictionary* options = @{ (__bridge NSString*)kAXTrustedCheckOptionPrompt: @YES };
		AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)options);
		report_("To use keyboard shortcuts, allow SoundRemote in System Settings > "
			"Privacy & Security > Accessibility. If it runs in a terminal, allow the terminal app.");
	}
	return false;
}
