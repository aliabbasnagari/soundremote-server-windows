#pragma once

#include <optional>
#include <string>

/// <summary>
/// Synchronous HTTP GET. Implementations: WinHTTP on Windows until Phase 6 replaces it
/// with Boost.Beast, Boost.Beast elsewhere.
/// </summary>
struct IHttpFetcher {
	virtual ~IHttpFetcher() = default;

	/// <summary>
	/// Fetches <c>url</c>.
	/// </summary>
	/// <returns>
	/// Response body as UTF-8, or an empty optional on failure.
	/// </returns>
	virtual std::optional<std::u8string> get(const std::string& url) = 0;
};