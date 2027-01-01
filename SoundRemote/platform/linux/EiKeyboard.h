#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>

#include <boost/asio/io_context.hpp>
#include <boost/asio/posix/stream_descriptor.hpp>

#include "platform/linux/X11KeyMap.h"
#include "portable/IKeystrokeInjector.h"

struct ei;
struct ei_device;
struct ei_event;
struct xkb_context;
struct xkb_keymap;

/// <summary>
/// Virtual keyboard of a Wayland desktop, connected with the libei library.
/// </summary>
class EiKeyboard final : public IKeystrokeInjector {
public:
	/// <param name="socket">Connection to the desktop. This object closes it.</param>
	/// <param name="onReady">Called once when keystrokes can be sent.</param>
	/// <param name="onDisconnected">Called once when the desktop ends the connection. Can destroy
	/// this object.</param>
	/// <exception cref="std::runtime_error">Thrown if libei can't use the socket.</exception>
	EiKeyboard(boost::asio::io_context& ioContext, int socket, std::function<void()> onReady,
		std::function<void()> onDisconnected);
	~EiKeyboard() override;
	EiKeyboard(const EiKeyboard&) = delete;
	EiKeyboard& operator=(const EiKeyboard&) = delete;

	bool send(const Keystroke& keystroke) override;

	/// <summary>
	/// Finds the key that produces the symbol without Shift: in the active layout, then in the
	/// other configured ones, then by its place on a US keyboard.
	/// </summary>
	/// <param name="keymap">Can be <c>nullptr</c></param>
	/// <returns>X11 keycode or 0 if there is no such key.</returns>
	static unsigned int findKeycode(xkb_keymap* keymap, unsigned int activeLayout,
		const X11KeyMap::Key& key);

private:
	using Clock = std::chrono::steady_clock;
	struct Deleter {
		void operator()(ei* context) const;
		void operator()(ei_device* device) const;
		void operator()(xkb_context* context) const;
		void operator()(xkb_keymap* keymap) const;
	};

	void waitForData();
	void onEvent(ei_event* event);
	void setDevice(ei_device* device);
	bool isNumLockOn() const;
	void press(unsigned int keycode, bool pressed);

	std::function<void()> onReady_;
	std::function<void()> onDisconnected_;
	std::unique_ptr<xkb_context, Deleter> xkb_;
	std::unique_ptr<ei, Deleter> ei_;
	boost::asio::posix::stream_descriptor descriptor_;
	/// Keyboard to use. Replaced by the desktop when the layouts change.
	std::unique_ptr<ei_device, Deleter> device_;
	std::unique_ptr<xkb_keymap, Deleter> keymap_;
	bool resumed_ = false;
	bool disconnected_ = false;
	unsigned int activeLayout_ = 0;
	unsigned int lockedModifiers_ = 0;
	/// State that Num Lock has after the keys sent last. Reports of it come with a delay.
	struct {
		bool on = false;
		Clock::time_point validUntil;
	} sentNumLock_;
	unsigned int sequence_ = 0;
	const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};
