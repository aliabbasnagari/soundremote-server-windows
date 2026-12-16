#pragma once

#include <functional>
#include <list>
#include <optional>
#include <span>
#include <string>

#include "portable/AudioFormat.h"
#include "portable/EndpointDevice.h"

/// <summary>
/// Portable replacement for <c>EDataFlow</c>.
/// </summary>
enum class DeviceFlow {
	render,
	capture
};

/// <summary>
/// Device hot-plug events. Mirrors the notification methods of <c>Devices</c>.
/// </summary>
struct IDeviceEvents {
	virtual ~IDeviceEvents() = default;

	virtual void onDeviceAdded() = 0;
	virtual void onDeviceRemoved(const std::wstring& removedDeviceId) = 0;
	virtual void onDefaultDeviceChanged(
		const DeviceFlow flow,
		const std::optional<std::wstring>& newDeviceId
	) = 0;
};

/// <summary>
/// Audio capture backend. One implementation per platform: WASAPI on Windows,
/// PipeWire (PulseAudio-compat API) on Linux, CoreAudio on macOS.
/// </summary>
struct IAudioCaptureBackend {
	virtual ~IAudioCaptureBackend() = default;

	/// <summary>
	/// Gets all endpoint devices for a flow.
	/// </summary>
	virtual std::list<EndpointDevice> getEndpointDevices(const DeviceFlow flow) = 0;

	/// <summary>
	/// Gets default device id for a flow. Empty optional if no default device is available.
	/// </summary>
	virtual std::optional<std::wstring> getDefaultDeviceId(const DeviceFlow flow) = 0;

	/// <summary>
	/// Registers a listener for device hot-plug events.
	/// </summary>
	virtual void registerDeviceEvents(IDeviceEvents* listener) = 0;

	/// <summary>
	/// Unregisters the device hot-plug listener.
	/// </summary>
	virtual void unregisterDeviceEvents() = 0;

	/// <summary>
	/// Starts capturing <c>deviceId</c>. <c>onPcm</c> is invoked with PCM buffers on the
	/// backend's capture thread until <c>stopCapture</c> is called. Returns false if the
	/// device could not be opened.
	/// </summary>
	virtual bool startCapture(
		const std::wstring& deviceId,
		const Audio::Format& requestedFormat,
		std::function<void(std::span<const char>)> onPcm
	) = 0;

	/// <summary>
	/// Stops an active capture.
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