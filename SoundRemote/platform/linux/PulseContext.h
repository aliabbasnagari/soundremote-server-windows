#pragma once

#include <functional>
#include <string>

#include <pulse/pulseaudio.h>

/// <summary>
/// Connection to the sound server through the PulseAudio API, which PipeWire also serves. Owns
/// the PulseAudio thread. Shared by device enumeration and capture.
/// </summary>
class PulseContext {
public:
	/// <summary>
	/// Holds the PulseAudio thread lock, required for any call that uses the context. Must not be
	/// used in PulseAudio callbacks, they already run with the lock held.
	/// </summary>
	class Lock {
	public:
		explicit Lock(const PulseContext& pulse) : mainloop_(pulse.mainloop_) {
			pa_threaded_mainloop_lock(mainloop_);
		}
		~Lock() { pa_threaded_mainloop_unlock(mainloop_); }
		Lock(const Lock&) = delete;
		Lock& operator=(const Lock&) = delete;
	private:
		pa_threaded_mainloop* mainloop_;
	};

	/// <summary>
	/// Connects to the default sound server and waits for the result.
	/// </summary>
	/// <exception cref="Audio::Error">Thrown if the connection fails.</exception>
	explicit PulseContext(const std::string& applicationName);
	~PulseContext();

	PulseContext(const PulseContext&) = delete;
	PulseContext& operator=(const PulseContext&) = delete;

	/// <summary>
	/// Sets a callback for losing the connection. It is called on the PulseAudio thread.
	/// </summary>
	void setDisconnectCallback(std::function<void()> callback);

	pa_context* get() const { return context_; }

	// The following methods must be called with the lock held.

	/// <summary>
	/// Waits until <c>signal</c> is called.
	/// </summary>
	void wait() const { pa_threaded_mainloop_wait(mainloop_); }
	void signal() const { pa_threaded_mainloop_signal(mainloop_, 0); }
	/// <summary>
	/// Waits for an operation to finish and releases it. Its callback must call <c>signal</c>.
	/// </summary>
	/// <returns>True if the operation finished, false if it failed or was cancelled.</returns>
	bool finish(pa_operation* operation) const;
	std::string lastError() const;

private:
	void close();

	pa_threaded_mainloop* mainloop_ = nullptr;
	pa_context* context_ = nullptr;
	std::function<void()> disconnectCallback_;
};
