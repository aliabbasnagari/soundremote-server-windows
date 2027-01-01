#pragma once

#include <atomic>
#include <list>
#include <memory>
#include <optional>
#include <string>

#include <boost/asio/io_context.hpp>

#include "portable/EndpointDevice.h"
#include "portable/IDeviceEnumerator.h"

/// <summary>
/// Device enumerator for audio systems that only tell that something changed. Finds what it was by
/// comparing the device lists.
/// </summary>
class SnapshotDeviceEnumerator : public IDeviceEnumerator {
public:
	// IDeviceEnumerator

	std::list<EndpointDevice> getEndpointDevices(const DeviceFlow flow) override;
	std::optional<std::wstring> getDefaultDeviceId(const DeviceFlow flow) override;
	void registerDeviceEvents(IDeviceEvents* listener) override;
	void unregisterDeviceEvents() override;

protected:
	struct Snapshot {
		std::list<EndpointDevice> playback;
		std::list<EndpointDevice> recording;
		std::optional<std::wstring> defaultPlaybackId;
		std::optional<std::wstring> defaultRecordingId;
	};

	/// Derived classes have to call <c>unregisterDeviceEvents</c> in their destructors.
	explicit SnapshotDeviceEnumerator(boost::asio::io_context& ioContext);

	virtual Snapshot takeSnapshot() const = 0;
	/// Starts calling <c>onSystemEvent</c> when devices change.
	virtual void subscribe() = 0;
	/// <c>onSystemEvent</c> must not be running or be called after this returns.
	virtual void unsubscribe() = 0;

	/// Can be called on any thread.
	void onSystemEvent();

private:
	struct Subscription {
		IDeviceEvents* listener;
		Snapshot lastSeen;
		// There are several events for one change, they are handled together
		std::atomic_bool refreshPending = false;
	};

	void refresh();

	boost::asio::io_context& ioContext_;
	std::shared_ptr<Subscription> subscription_;
};
