#pragma once

#include <memory>

#include <boost/asio/io_context.hpp>

#include "app/SnapshotDeviceEnumerator.h"

/// <summary>
/// CoreAudio devices. Before macOS 14.2 only the virtual devices that loop audio back, like
/// BlackHole, are listed as playback devices, because the others can't be captured.
/// </summary>
class CoreAudioDeviceEnumerator final : public SnapshotDeviceEnumerator {
public:
	explicit CoreAudioDeviceEnumerator(boost::asio::io_context& ioContext);
	~CoreAudioDeviceEnumerator() override;

private:
	struct Listeners;

	// SnapshotDeviceEnumerator

	Snapshot takeSnapshot() const override;
	void subscribe() override;
	void unsubscribe() override;

	std::unique_ptr<Listeners> listeners_;
};
