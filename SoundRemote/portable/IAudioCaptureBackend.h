#pragma once

#include <functional>
#include <span>

#include "portable/AudioFormat.h"

/// <summary>
/// Audio capture backend. One implementation per platform: WASAPI on Windows,
/// PulseAudio API (also served by PipeWire) on Linux, CoreAudio on macOS.
/// Device enumeration and hot-plug events live in <c>IDeviceEnumerator</c>.
/// </summary>
struct IAudioCaptureBackend {
	virtual ~IAudioCaptureBackend() = default;

	/// <summary>
	/// Starts capturing <c>deviceId</c>. <c>onPcm</c> is invoked with PCM buffers until
	/// <c>stopCapture</c> is called.
	/// <para>
	/// <c>onPcm</c> must be invoked on the application's <c>io_context</c> thread: its receiver
	/// shares encoders and client lists with the network code without locking. Backends whose
	/// audio API calls back on its own thread must copy the data and post it. <c>onPcm</c> must
	/// not be invoked after <c>stopCapture</c> returns, including from already posted handlers.
	/// </para>
	/// </summary>
	/// <returns>True if the capture started.</returns>
	/// <remarks>
	/// Implementations may throw a platform error (e.g. <c>Audio::Error</c> on Windows)
	/// when the device cannot be opened; a <c>false</c> return signals a non-exceptional
	/// failure to start.
	/// </remarks>
	virtual bool startCapture(
		const std::wstring& deviceId,
		const Audio::Format& requestedFormat,
		std::function<void(std::span<const char>)> onPcm
	) = 0;

	/// <summary>
	/// Stops an active capture. Safe to call when no capture is active.
	/// </summary>
	virtual void stopCapture() = 0;

	/// <summary>
	/// True if the captured audio format differs from the requested one, i.e. resampling
	/// is required. Valid after <c>startCapture</c>.
	/// </summary>
	virtual bool resampleRequired() const = 0;

	/// <summary>
	/// Format of the audio actually delivered by the device. Valid after <c>startCapture</c>.
	/// </summary>
	virtual Audio::Format capturedFormat() const = 0;

	/// <summary>
	/// Gets the peak sample value for the captured audio.
	/// </summary>
	/// <returns>Peak value in range 0.0 to 1.0. Returns -1 on fail.</returns>
	virtual float getPeakValue() const = 0;
};