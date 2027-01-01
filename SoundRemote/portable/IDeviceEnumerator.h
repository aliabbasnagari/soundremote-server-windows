#pragma once

#include <list>
#include <optional>
#include <string>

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
/// Audio device enumeration and hot-plug events. One implementation per platform:
/// MMDevice API on Windows, PulseAudio API on Linux, CoreAudio on macOS.
/// </summary>
struct IDeviceEnumerator {
	virtual ~IDeviceEnumerator() = default;

	/// <summary>
	/// Gets all endpoint devices for a flow.
	/// </summary>
	virtual std::list<EndpointDevice> getEndpointDevices(const DeviceFlow flow) = 0;

	/// <summary>
	/// Gets default device id for a flow. Empty optional if no default device is available.
	/// </summary>
	virtual std::optional<std::wstring> getDefaultDeviceId(const DeviceFlow flow) = 0;

	/// <summary>
	/// Registers a listener for device hot-plug events. The listener is called on the
	/// application's <c>io_context</c> thread.
	/// </summary>
	virtual void registerDeviceEvents(IDeviceEvents* listener) = 0;

	/// <summary>
	/// Unregisters the device hot-plug listener.
	/// </summary>
	virtual void unregisterDeviceEvents() = 0;
};