#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <boost/asio/io_context.hpp>

struct IAudioCaptureBackend;
struct IDeviceEnumerator;
struct IKeystrokeInjector;
class Settings;

/// <summary>
/// What the server needs from the operating system. Each platform implements the class and
/// defines the static functions.
/// </summary>
class Platform {
public:
	using Report = std::function<void(const std::string& text)>;

	virtual ~Platform() = default;

	/// <param name="ioContext">
	/// Runs on the server thread. If audio is lost for good, it gets a handler that throws.
	/// </param>
	/// <exception cref="std::exception">Thrown if there is no sound server.</exception>
	static std::unique_ptr<Platform> create(boost::asio::io_context& ioContext);

	/// The settings file to use if the user didn't specify one.
	static std::filesystem::path defaultConfigPath();
	/// The same for the help text, where the home directory is "~".
	static const char* defaultConfigDescription();

	virtual IDeviceEnumerator& deviceEnumerator() = 0;

	/// <summary>
	/// Why audio of the playback devices can't be captured, if something has to be installed
	/// first. A recording device is not selected instead of them then.
	/// </summary>
	virtual std::optional<std::string> playbackProblem() { return std::nullopt; }

	/// <param name="restart">
	/// Called on the server thread if the capture has to be started again, for example because the
	/// device changed its sample rate. Can destroy the backend.
	/// </param>
	/// <param name="report">Called on the server thread with what the user should know.</param>
	virtual std::unique_ptr<IAudioCaptureBackend> createCapture(std::function<void()> restart,
		Report report) = 0;

	/// <param name="report">Called on the server thread with what the user should know.</param>
	/// <returns>The injector or null if shortcuts can't work.</returns>
	virtual std::unique_ptr<IKeystrokeInjector> createKeystrokeInjector(Settings& settings,
		Report report) = 0;
};
