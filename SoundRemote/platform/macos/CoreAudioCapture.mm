#include "CoreAudioCapture.h"

#import <AVFoundation/AVFoundation.h>
#include <CoreAudio/CoreAudio.h>
#include <dispatch/dispatch.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <list>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include <boost/asio/post.hpp>

#include "platform/macos/CoreAudioUtil.h"
#include "platform/macos/ProcessTap.h"
#include "portable/AudioError.h"

namespace {
	// macOS waits a minute for the answer to the permission request. CoreAudio doesn't work in this
	// process after that.
	constexpr auto permissionTimeout = std::chrono::seconds(55);

	constexpr auto playbackNotAllowed =
		"There will be only silence: capturing audio is not allowed. Allow SoundRemote in System "
		"Settings > Privacy & Security > Screen & System Audio Recording and start it again. If it "
		"runs in a terminal, allow the terminal app.";
	constexpr auto recordingNotAllowed =
		"There will be only silence: using recording devices is not allowed. Allow SoundRemote in "
		"System Settings > Privacy & Security > Microphone and start it again. If it runs in a "
		"terminal, allow the terminal app.";

	float peakOf(const std::vector<float>& samples) {
		float peak = 0.0f;
		for (const float sample : samples) {
			peak = std::max(peak, std::abs(sample));
		}
		return std::min(peak, 1.0f);
	}

	dispatch_queue_t createAudioQueue() {
		return dispatch_queue_create("SoundRemote.capture", dispatch_queue_attr_make_with_qos_class(
			DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));
	}
}

/// <summary>
/// One capture. CoreAudio and the permission request can still have references to it after the
/// capture is stopped, so everything they do goes through <c>post</c>.
/// </summary>
struct CoreAudioCapture::Session : std::enable_shared_from_this<Session> {
	std::mutex mutex;
	/// Null after the capture is stopped. Written on the thread of the io_context.
	boost::asio::io_context* ioContext = nullptr;
	std::function<void(std::span<const char>)> onPcm;
	std::function<void()> restart;
	std::function<void(const std::string&)> report;
	std::atomic<float> peak = -1.0f;

	dispatch_queue_t queue = createAudioQueue();
	std::unique_ptr<ProcessTap> tap;
	AudioObjectID device = kAudioObjectUnknown;
	AudioDeviceIOProcID ioProc = nullptr;
	std::list<CoreAudio::PropertyListener> listeners;

	/// Calls the function from the io_context if the capture isn't stopped by then.
	template<typename Function>
	void post(Function function) {
		const std::lock_guard lock(mutex);
		if (!ioContext) { return; }
		boost::asio::post(*ioContext,
			[weak = weak_from_this(), function = std::move(function)]() {
				const auto session = weak.lock();
				if (session && session->ioContext) { function(*session); }
			});
	}

	void onAudio(const AudioBufferList& audio) {
		auto samples = CoreAudio::toStereo(audio);
		if (samples.empty()) { return; }
		peak = peakOf(samples);
		post([samples = std::move(samples)](Session& session) {
			session.onPcm({ reinterpret_cast<const char*>(samples.data()),
				samples.size() * sizeof(float) });
		});
	}

	/// <summary>
	/// Watches a device for the changes after which the capture can't continue.
	/// </summary>
	/// <returns>Sample rate of the device. If it changes, the capture is restarted.</returns>
	std::optional<Float64> watch(AudioObjectID object) {
		const auto rate = CoreAudio::get<Float64>(object, kAudioDevicePropertyNominalSampleRate);
		listeners.emplace_back(object, kAudioDevicePropertyNominalSampleRate, queue,
			[this, object, rate]() {
				const auto newRate = CoreAudio::get<Float64>(object,
					kAudioDevicePropertyNominalSampleRate);
				if (newRate && newRate != rate) {
					post([](Session& session) { session.restart(); });
				}
			});
		listeners.emplace_back(object, kAudioDevicePropertyDeviceIsAlive, queue,
			[this, object]() {
				if (CoreAudio::get<UInt32>(object, kAudioDevicePropertyDeviceIsAlive)
					.value_or(0) != 0) {
					return;
				}
				post([](Session&) {
					throw Audio::Error(
						"Audio capture stopped: the device is no longer available.");
				});
			});
		return rate;
	}

	void requestRecordingPermission() {
		const auto status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
		if (AVAuthorizationStatusNotDetermined == status) {
			const auto weak = weak_from_this();
			[AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
				completionHandler:^(BOOL granted) {
					const auto session = weak.lock();
					if (!session) { return; }
					session->post([granted](Session& current) {
						if (granted) {
							current.restart();
						} else {
							current.report(recordingNotAllowed);
						}
					});
				}];
		} else if (status != AVAuthorizationStatusAuthorized) {
			report(recordingNotAllowed);
		}
	}
};

CoreAudioCapture::CoreAudioCapture(boost::asio::io_context& ioContext,
	std::function<void()> restart, std::function<void(const std::string& text)> report)
	: ioContext_(ioContext), restart_(std::move(restart)), report_(std::move(report)) {
}

CoreAudioCapture::~CoreAudioCapture() {
	stopCapture();
}

bool CoreAudioCapture::startCapture(
	const std::wstring& deviceId,
	const Audio::Format&,
	std::function<void(std::span<const char>)> onPcm
) {
	stopCapture();
	const auto id = CoreAudio::DeviceId::parse(deviceId);
	const auto selected = id ? CoreAudio::findDevice(id->uid) : std::nullopt;
	if (!selected) { throw Audio::Error("The audio device is not available."); }

	session_ = std::make_shared<Session>();
	session_->ioContext = &ioContext_;
	session_->onPcm = std::move(onPcm);
	session_->restart = restart_;
	session_->report = report_;
	try {
		const bool useTap = DeviceFlow::render == id->flow && CoreAudio::canTapPlayback();
		if (useTap) {
			session_->tap = std::make_unique<ProcessTap>(*selected);
			session_->device = session_->tap->device();
			session_->watch(*selected);
		} else {
			session_->device = *selected;
			session_->requestRecordingPermission();
		}
		const auto rate = session_->watch(session_->device);
		if (!rate || *rate <= 0.0) {
			throw Audio::Error("Couldn't get the sample rate of the audio device.");
		}
		format_ = {
			.sampleRate = static_cast<int>(std::lround(*rate)),
			.channelCount = 2,
			.sampleSize = 32,
			.sampleType = Audio::SampleType::Float
		};

		// The first time it waits until the user answers the permission request for the tap
		const auto startTime = std::chrono::steady_clock::now();
		// The session is destroyed after the calls end, see stopCapture
		Session* const session = session_.get();
		auto status = AudioDeviceCreateIOProcIDWithBlock(&session_->ioProc, session_->device,
			session_->queue,
			^(const AudioTimeStamp*, const AudioBufferList* input, const AudioTimeStamp*,
				AudioBufferList*, const AudioTimeStamp*) {
				if (input) { session->onAudio(*input); }
			});
		if (std::chrono::steady_clock::now() - startTime > permissionTimeout) {
			throw Audio::Error("The request to capture audio was not answered. "
				"Start SoundRemote again to repeat it.");
		}
		if (noErr == status) { status = AudioDeviceStart(session_->device, session_->ioProc); }
		if (status != noErr) {
			throw Audio::Error("Couldn't capture audio: " + CoreAudio::describe(status) + ".");
		}
		if (useTap && !session_->tap->isAllowed()) { report_(playbackNotAllowed); }
	} catch (...) {
		stopCapture();
		throw;
	}
	return true;
}

void CoreAudioCapture::stopCapture() {
	// The caller can be a function posted by the session, which keeps a reference to it
	const auto session = std::exchange(session_, nullptr);
	if (!session) { return; }
	{
		const std::lock_guard lock(session->mutex);
		session->ioContext = nullptr;
	}
	session->listeners.clear();
	if (session->ioProc) {
		AudioDeviceStop(session->device, session->ioProc);
		AudioDeviceDestroyIOProcID(session->device, session->ioProc);
		session->ioProc = nullptr;
	}
	// Waits for the audio that is already in the queue
	dispatch_sync(session->queue, ^{});
	session->tap.reset();
}

bool CoreAudioCapture::resampleRequired() const {
	return true;
}

Audio::Format CoreAudioCapture::capturedFormat() const {
	return format_;
}

float CoreAudioCapture::getPeakValue() const {
	return session_ ? session_->peak.load() : -1.0f;
}
