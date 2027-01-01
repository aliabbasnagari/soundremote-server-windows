#include <memory>

#include <boost/asio/io_context.hpp>

#include "pch.h"
#include "domain/Clients.h"
#include "network/Server.h"

namespace {
	// Shutting down unconnected UDP sockets fails on Linux and macOS, the destructor must handle it.
	TEST(Server, CanBeDestroyed) {
		boost::asio::io_context context;
		auto server = std::make_unique<Server>(0, 0, context, std::make_shared<Clients>());
		context.poll();

		server.reset();
		context.restart();
		context.poll();

		SUCCEED();
	}
}
