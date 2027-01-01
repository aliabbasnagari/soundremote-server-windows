#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <stdexcept>
#include <utility>

#include <boost/asio/error.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/steady_timer.hpp>

#include "common/Util.h"

/// <summary>
/// Calls a callback periodically on the <c>io_context</c> thread. All methods must be called on
/// that thread too.
/// <para>
/// Once <c>stop</c> returns or the timer is destroyed, the callback will not be called again.
/// <c>steady_timer::cancel</c> alone doesn't guarantee that: if the timer has already expired, its
/// handler is queued and runs later without an error, when its owner may no longer exist.
/// </para>
/// </summary>
class PeriodicTimer {
public:
	explicit PeriodicTimer(boost::asio::io_context& ioContext) : timer_(ioContext) {}
	~PeriodicTimer() { stop(); }

	PeriodicTimer(const PeriodicTimer&) = delete;
	PeriodicTimer& operator=(const PeriodicTimer&) = delete;

	/// <summary>
	/// Starts the timer, the first call is made after one period. Restarts it if it is running.
	/// </summary>
	void start(std::chrono::steady_clock::duration period, std::function<void()> callback) {
		stop();
		run_ = std::make_shared<Run>(Run{ period, std::move(callback) });
		timer_.expires_after(period);
		wait();
	}

	/// <summary>
	/// Stops the timer. Safe to call when it is not running and from the callback.
	/// </summary>
	void stop() {
		run_.reset();
		timer_.cancel();
	}

private:
	struct Run {
		std::chrono::steady_clock::duration period;
		std::function<void()> callback;
	};

	void wait() {
		timer_.async_wait([this, run = std::weak_ptr<Run>(run_)](
			const boost::system::error_code& ec) {
			auto active = run.lock();
			// Stopped or destroyed, "this" must not be used
			if (!active) { return; }
			if (ec) {
				if (ec == boost::asio::error::operation_aborted) { return; }
				throw std::runtime_error(Util::makeAppErrorText("Timer", ec.message()));
			}
			active->callback();
			const auto period = active->period;
			active.reset();
			// The callback might have stopped or destroyed the timer
			if (run.expired()) { return; }
			// Count from the previous expiry so the callback duration doesn't add up to a drift
			timer_.expires_at(timer_.expiry() + period);
			wait();
		});
	}

	boost::asio::steady_timer timer_;
	std::shared_ptr<Run> run_;
};
