#include "EiKeyboard.h"

#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

#include <libei.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>

#include "domain/Keystroke.h"

namespace {
	// X11 keycodes are evdev codes shifted by this
	constexpr unsigned int evdevOffset = 8;
	constexpr unsigned int numLockKeycode = 77;
	constexpr auto reportDelay = std::chrono::milliseconds(300);

	xkb_keymap* readKeymap(xkb_context* context, ei_device* device) {
		auto* source = ei_device_keyboard_get_keymap(device);
		if (!source || ei_keymap_get_type(source) != EI_KEYMAP_TYPE_XKB) { return nullptr; }
		const auto size = ei_keymap_get_size(source);
		void* data = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, ei_keymap_get_fd(source), 0);
		if (data == MAP_FAILED) { return nullptr; }
		const auto* text = static_cast<const char*>(data);
		// The size includes the terminating zero, which the parser doesn't accept
		size_t length = size;
		while (length > 0 && text[length - 1] == '\0') { --length; }
		auto* keymap = xkb_keymap_new_from_buffer(context, text, length,
			XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
		munmap(data, size);
		return keymap;
	}
}

void EiKeyboard::Deleter::operator()(ei* context) const { ei_unref(context); }
void EiKeyboard::Deleter::operator()(ei_device* device) const { ei_device_unref(device); }
void EiKeyboard::Deleter::operator()(xkb_context* context) const { xkb_context_unref(context); }
void EiKeyboard::Deleter::operator()(xkb_keymap* keymap) const { xkb_keymap_unref(keymap); }

EiKeyboard::EiKeyboard(boost::asio::io_context& ioContext, const int socket,
	std::function<void()> onReady, std::function<void()> onDisconnected)
	: onReady_(std::move(onReady)), onDisconnected_(std::move(onDisconnected)),
	xkb_(xkb_context_new(XKB_CONTEXT_NO_FLAGS)), ei_(ei_new_sender(nullptr)),
	descriptor_(ioContext) {
	if (!xkb_ || !ei_) {
		::close(socket);
		throw std::runtime_error("couldn't create a virtual keyboard");
	}
	ei_configure_name(ei_.get(), "SoundRemote");
	// Closes the socket on failure too
	if (ei_setup_backend_fd(ei_.get(), socket) != 0) {
		throw std::runtime_error("couldn't connect the virtual keyboard");
	}
	// A duplicate, because both libei and the descriptor close theirs
	const int fd = dup(ei_get_fd(ei_.get()));
	if (fd < 0) { throw std::runtime_error("couldn't connect the virtual keyboard"); }
	descriptor_.assign(fd);
	waitForData();
}

EiKeyboard::~EiKeyboard() {
	*alive_ = false;
}

bool EiKeyboard::send(const Keystroke& keystroke) {
	if (!device_ || !resumed_ || disconnected_) { return false; }

	auto vkCodes = keystroke.modKeys();
	vkCodes.push_back(keystroke.key());
	std::vector<unsigned int> keycodes;
	bool needsNumLock = false;
	for (const int vkCode : vkCodes) {
		const auto key = X11KeyMap::find(vkCode);
		const auto keycode = key ? findKeycode(keymap_.get(), activeLayout_, *key) : 0;
		if (keycode <= evdevOffset) { return false; }
		keycodes.push_back(keycode);
		needsNumLock = needsNumLock || key->needsNumLock;
	}

	const bool numLockOn = isNumLockOn();
	const bool toggleNumLock = needsNumLock && !numLockOn;
	const auto tapNumLock = [this]() {
		press(numLockKeycode, true);
		press(numLockKeycode, false);
	};
	ei_device_start_emulating(device_.get(), ++sequence_);
	if (toggleNumLock) { tapNumLock(); }
	for (const auto keycode : keycodes) { press(keycode, true); }
	for (auto keycode = keycodes.rbegin(); keycode != keycodes.rend(); ++keycode) {
		press(*keycode, false);
	}
	if (toggleNumLock) { tapNumLock(); }
	ei_device_stop_emulating(device_.get());

	const bool isNumLockKey = keycodes.back() == numLockKeycode;
	if (toggleNumLock || isNumLockKey) {
		sentNumLock_ = { isNumLockKey ? !numLockOn : numLockOn, Clock::now() + reportDelay };
	}
	return true;
}

unsigned int EiKeyboard::findKeycode(xkb_keymap* keymap, const unsigned int activeLayout,
	const X11KeyMap::Key& key) {
	if (!keymap) { return key.usKeycode; }
	const auto findInLayout = [&](xkb_layout_index_t layout) -> unsigned int {
		const auto maxKeycode = xkb_keymap_max_keycode(keymap);
		for (auto code = xkb_keymap_min_keycode(keymap); code <= maxKeycode; ++code) {
			// A key can have fewer layouts than the keyboard, then this wraps the index
			const xkb_keysym_t* symbols = nullptr;
			if (xkb_keymap_key_get_syms_by_level(keymap, code, layout, 0, &symbols) == 1
				&& symbols[0] == key.keysym) {
				return code;
			}
		}
		return 0;
	};
	if (const auto keycode = findInLayout(activeLayout)) { return keycode; }
	for (xkb_layout_index_t layout = 0; layout < xkb_keymap_num_layouts(keymap); ++layout) {
		if (layout == activeLayout) { continue; }
		if (const auto keycode = findInLayout(layout)) { return keycode; }
	}
	return key.usKeycode;
}

void EiKeyboard::waitForData() {
	descriptor_.async_wait(boost::asio::posix::stream_descriptor::wait_read,
		[this, alive = alive_](const boost::system::error_code& ec) {
			if (ec || !*alive) { return; }
			ei_dispatch(ei_.get());
			while (auto* event = ei_get_event(ei_.get())) {
				onEvent(event);
				ei_event_unref(event);
			}
			if (disconnected_) {
				// Last, it can destroy this object
				if (const auto handler = std::exchange(onDisconnected_, nullptr)) { handler(); }
				return;
			}
			if (device_ && resumed_) {
				if (const auto handler = std::exchange(onReady_, nullptr)) { handler(); }
			}
			if (*alive) { waitForData(); }
		});
}

void EiKeyboard::onEvent(ei_event* event) {
	auto* device = ei_event_get_device(event);
	switch (ei_event_get_type(event)) {
	case EI_EVENT_SEAT_ADDED:
		ei_seat_bind_capabilities(ei_event_get_seat(event), EI_DEVICE_CAP_KEYBOARD, nullptr);
		break;
	case EI_EVENT_DEVICE_ADDED:
		if (ei_device_has_capability(device, EI_DEVICE_CAP_KEYBOARD)) { setDevice(device); }
		break;
	case EI_EVENT_DEVICE_REMOVED:
		if (device == device_.get()) { setDevice(nullptr); }
		break;
	case EI_EVENT_DEVICE_RESUMED:
		if (device == device_.get()) { resumed_ = true; }
		break;
	case EI_EVENT_DEVICE_PAUSED:
		if (device == device_.get()) { resumed_ = false; }
		break;
	case EI_EVENT_KEYBOARD_MODIFIERS:
		if (device == device_.get()) {
			activeLayout_ = ei_event_keyboard_get_xkb_group(event);
			lockedModifiers_ = ei_event_keyboard_get_xkb_mods_locked(event);
		}
		break;
	case EI_EVENT_DISCONNECT:
		disconnected_ = true;
		break;
	default:
		break;
	}
}

void EiKeyboard::setDevice(ei_device* device) {
	resumed_ = false;
	keymap_.reset(device ? readKeymap(xkb_.get(), device) : nullptr);
	device_.reset(device ? ei_device_ref(device) : nullptr);
}

bool EiKeyboard::isNumLockOn() const {
	if (Clock::now() < sentNumLock_.validUntil) { return sentNumLock_.on; }
	if (!keymap_) { return true; }	// Unknown, don't touch it
	const auto index = xkb_keymap_mod_get_index(keymap_.get(), "Mod2");
	return index != XKB_MOD_INVALID && (lockedModifiers_ & (1u << index)) != 0;
}

void EiKeyboard::press(const unsigned int keycode, const bool pressed) {
	ei_device_keyboard_key(device_.get(), keycode - evdevOffset, pressed);
	ei_device_frame(device_.get(), ei_now(ei_.get()));
}
