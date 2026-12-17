#pragma once

#include <stdexcept>
#include <string>

namespace Audio {
	/// <summary>
	/// Audio error carrying a human-readable message. Thrown by the platform capture
	/// backends and encoders; the application event loop shows the message and recovers
	/// where possible instead of exiting.
	/// </summary>
	class Error : public std::runtime_error {
	public:
		Error(const std::string& what) : std::runtime_error(what) {};
	};
}