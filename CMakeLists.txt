cmake_minimum_required(VERSION 3.20)

project(SoundRemote
	VERSION 0.7.0
	DESCRIPTION "SoundRemote server - streams system audio to paired SoundRemote clients"
	LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

configure_file(
	"${CMAKE_CURRENT_SOURCE_DIR}/SoundRemote/version.h.in"
	"${CMAKE_CURRENT_BINARY_DIR}/generated/version.h"
)
include_directories("${CMAKE_CURRENT_BINARY_DIR}/generated")
include_directories("${CMAKE_CURRENT_SOURCE_DIR}/SoundRemote")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

if(MSVC)
	add_compile_options(/W3 /permissive-)

	if(VCPKG_TARGET_TRIPLET MATCHES "static$")
		# The static vcpkg triplet builds dependencies with the static CRT (/MT);
		# our targets must match it or linking fails with RuntimeLibrary mismatches.
		# vcpkg does not set this for consumers, so do it here.
		set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
	endif()
endif()

if(WIN32)
	enable_language(RC)

	find_package(Boost REQUIRED)
	find_package(Opus CONFIG REQUIRED)
	find_package(SimpleIni CONFIG REQUIRED)

	# soxr ships no CMake package config (vcpkg only installs pkg-config metadata),
	# so build an imported target from the installed headers and library.
	find_path(SOXR_INCLUDE_DIR "soxr.h")
	find_library(SOXR_LIBRARY_RELEASE "soxr")
	find_library(SOXR_LIBRARY_DEBUG "soxr" HINTS "${SOXR_INCLUDE_DIR}/../debug/lib" NO_DEFAULT_PATH)
	if(NOT SOXR_INCLUDE_DIR OR NOT SOXR_LIBRARY_RELEASE)
		message(FATAL_ERROR "soxr not found (expected via vcpkg)")
	endif()
	if(NOT SOXR_LIBRARY_DEBUG)
		set(SOXR_LIBRARY_DEBUG "${SOXR_LIBRARY_RELEASE}")
	endif()
	if(NOT TARGET soxr::soxr)
		add_library(soxr::soxr UNKNOWN IMPORTED)
		set_target_properties(soxr::soxr PROPERTIES
			IMPORTED_LOCATION "${SOXR_LIBRARY_RELEASE}"
			IMPORTED_LOCATION_DEBUG "${SOXR_LIBRARY_DEBUG}"
			INTERFACE_INCLUDE_DIRECTORIES "${SOXR_INCLUDE_DIR}")
	endif()

	# Shared domain code, linked by both the app and the test suite.
	# Mirrors the object list Tests.vcxproj links today; grows into the
	# portable/ layer in Phase 2 of the cross-platform plan (PHASES.md).
	add_library(soundremote_core STATIC
		SoundRemote/Settings.cpp
		SoundRemote/audio/AudioUtil.cpp
		SoundRemote/audio/EncoderOpus.cpp
		SoundRemote/audio/SoxrResampler.cpp
		SoundRemote/common/Util.cpp
		SoundRemote/domain/Clients.cpp
		SoundRemote/domain/Devices.cpp
		SoundRemote/domain/Keystroke.cpp
		SoundRemote/network/NetUtil.cpp
	)

	target_compile_definitions(soundremote_core PUBLIC
		_WIN32_WINNT=0x0601
		WIN32_LEAN_AND_MEAN
		NOMINMAX
		BOOST_JSON_NO_LIB
		BOOST_CONTAINER_NO_LIB
		UNICODE
		_UNICODE
	)

	target_link_libraries(soundremote_core PUBLIC
		Boost::boost
		Opus::opus
		soxr::soxr
		SimpleIni::SimpleIni
		iphlpapi
	)

	add_executable(SoundRemote WIN32
		SoundRemote/SoundRemoteApp.cpp
		SoundRemote/platform/win/AudioCapture.cpp
		SoundRemote/platform/win/AudioResampler.cpp
		SoundRemote/audio/CapturePipe.cpp
		SoundRemote/platform/win/DeviceEventListener.cpp
		SoundRemote/network/Server.cpp
		SoundRemote/network/UpdateChecker.cpp
		SoundRemote/ui/Controls.cpp
		SoundRemote/ui/resources/SoundRemote.rc
	)

	target_include_directories(SoundRemote PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/SoundRemote/ui/resources"
	)

	target_compile_definitions(SoundRemote PRIVATE _WINDOWS)

	target_link_libraries(SoundRemote PRIVATE
		soundremote_core
		mfplat
		version
		winhttp
		ws2_32
	)

	# Test suite is Windows-only for now: every header it exercises still
	# pulls in Windows.h / mmdeviceapi.h. Becomes portable in Phase 2/3.
	find_package(GTest CONFIG REQUIRED)
	enable_testing()

	add_executable(Tests
		Tests/ClientsTest.cpp
		Tests/DevicesTest.cpp
		Tests/EncoderOpusTest.cpp
		Tests/KeystrokeTest.cpp
		Tests/NetUtilTest.cpp
		Tests/SettingsTest.cpp
		Tests/SoxrResamplerTest.cpp
		Tests/UtilTest.cpp
		Tests/header_tests/AudioCaptureHTest.cpp
		Tests/header_tests/AudioResamplerHTest.cpp
		Tests/header_tests/AudioUtilHTest.cpp
		Tests/header_tests/CapturePipeHTest.cpp
		Tests/header_tests/ClientsHTest.cpp
		Tests/header_tests/ControlsHTest.cpp
		Tests/header_tests/DevicesHTest.cpp
		Tests/header_tests/EncoderOpusHTest.cpp
		Tests/header_tests/KeystrokeHTest.cpp
		Tests/header_tests/NetDefinesHTest.cpp
		Tests/header_tests/NetUtilHTest.cpp
		Tests/header_tests/PortableInterfacesHTest.cpp
		Tests/header_tests/ServerHTest.cpp
		Tests/header_tests/SettingsHTest.cpp
		Tests/header_tests/SoundRemoteAppHTest.cpp
		Tests/header_tests/SoxrResamplerHTest.cpp
		Tests/header_tests/UpdateCheckerHTest.cpp
		Tests/header_tests/UtilHTest.cpp
	)

	target_include_directories(Tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Tests")

	target_compile_definitions(Tests PRIVATE _CONSOLE)

	target_link_libraries(Tests PRIVATE
		soundremote_core
		GTest::gmock_main
	)

	add_test(NAME Tests COMMAND Tests)
else()
	# Phase 1 stub: keeps configure/build/CI green on Linux and macOS while
	# the platform abstraction layer (Phase 2) and real backends (Phases 3-5)
	# land. See PHASES.md.
	add_executable(SoundRemote
		SoundRemote/platform/StubMain.cpp
	)
endif()