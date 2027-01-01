#include <chrono>
#include <memory>
#include <stdexcept>
#include <thread>

#include <boost/asio/io_context.hpp>

#include "pch.h"
#include "common/PeriodicTimer.h"

namespace {
	using namespace std::chrono_literals;

	TEST(PeriodicTimer, CallsPeriodicallyUntilStopped) {
		boost::asio::io_context context;
		PeriodicTimer timer(context);
		int calls = 0;
		timer.start(1ms, [&]() {
			if (++calls == 3) { timer.stop(); }
		});

		context.run();

		EXPECT_EQ(calls, 3);
	}

	// Both timers expire before the context runs, so their handlers are queued together and
	// cancelling the second one is too late. It must not be called anyway.
	TEST(PeriodicTimer, DestroyedTimerIsNotCalledWhenAlreadyExpired) {
		boost::asio::io_context context;
		auto first = std::make_unique<PeriodicTimer>(context);
		auto second = std::make_unique<PeriodicTimer>(context);
		int calls = 0;
		const auto destroyBoth = [&]() {
			++calls;
			first.reset();
			second.reset();
		};
		first->start(1ms, destroyBoth);
		second->start(1ms, destroyBoth);
		std::this_thread::sleep_for(20ms);

		context.run();

		EXPECT_EQ(calls, 1);
	}

	TEST(PeriodicTimer, RestartDropsThePreviousCallback) {
		boost::asio::io_context context;
		PeriodicTimer timer(context);
		int oldCalls = 0;
		int newCalls = 0;
		timer.start(1ms, [&]() { ++oldCalls; });
		std::this_thread::sleep_for(5ms);
		timer.start(1ms, [&]() {
			++newCalls;
			timer.stop();
		});

		context.run();

		EXPECT_EQ(oldCalls, 0);
		EXPECT_EQ(newCalls, 1);
	}

	TEST(PeriodicTimer, StopsWhenTheCallbackThrows) {
		boost::asio::io_context context;
		PeriodicTimer timer(context);
		int calls = 0;
		timer.start(1ms, [&]() {
			++calls;
			throw std::runtime_error("test");
		});

		EXPECT_THROW(context.run(), std::runtime_error);
		context.run();

		EXPECT_EQ(calls, 1);
	}
}
