#pragma once

#include <memory>

#include <boost/asio/io_context.hpp>

#include "app/SnapshotDeviceEnumerator.h"

class PulseContext;

/// <summary>
/// Audio devices of a PulseAudio or PipeWire server. Device ids are names of the sources to
/// record from: for a playback device it is the monitor source of its sink, so the id can be
/// passed to <c>PulseAudioCapture</c> regardless of the flow.
/// </summary>
class PulseDeviceEnumerator final : public SnapshotDeviceEnumerator {
public:
	PulseDeviceEnumerator(std::shared_ptr<PulseContext> pulse,
		boost::asio::io_context& ioContext);
	~PulseDeviceEnumerator() override;

private:
	// SnapshotDeviceEnumerator

	Snapshot takeSnapshot() const override;
	void subscribe() override;
	void unsubscribe() override;

	std::shared_ptr<PulseContext> pulse_;
};
