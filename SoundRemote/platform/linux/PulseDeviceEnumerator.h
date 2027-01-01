#pragma once

#include <atomic>
#include <list>
#include <memory>
#include <optional>
#include <string>

#include <boost/asio/io_context.hpp>

#include "portable/EndpointDevice.h"
#include "portable/IDeviceEnumerator.h"

class PulseContext;

/// <summary>
/// Audio devices of a PulseAudio or PipeWire server. Device ids are names of the sources to
/// record from: for a playback device it is the monitor source of its sink, so the id can be
/// passed to <c>PulseAudioCapture</c> regardless of the flow.
/// </summary>
class PulseDeviceEnumerator final : public IDeviceEnumerator {
public:
	PulseDeviceEnumerator(std::shared_ptr<PulseContext> pulse,
		boost::asio::io_context& ioContext);
	~PulseDeviceEnumerator() override;

	// IDeviceEnumerator

	std::list<EndpointDevice> getEndpointDevices(const DeviceFlow flow) override;
	std::optional<std::wstring> getDefaultDeviceId(const DeviceFlow flow) override;
	void registerDeviceEvents(IDeviceEvents* listener) override;
	void unregisterDeviceEvents() override;

private:
	struct Snapshot {
		std::list<EndpointDevice> playback;
		std::list<EndpointDevice> recording;
		std::optional<std::wstring> defaultPlaybackId;
		std::optional<std::wstring> defaultRecordingId;
	};

	struct Subscription {
		IDeviceEvents* listener;
		Snapshot lastSeen;
		// Server sends several events for one change, they are handled together
		std::atomic_bool refreshPending = false;
	};

	Snapshot takeSnapshot() const;
	void onServerEvent();
	void refresh();

	std::shared_ptr<PulseContext> pulse_;
	boost::asio::io_context& ioContext_;
	std::shared_ptr<Subscription> subscription_;
};
