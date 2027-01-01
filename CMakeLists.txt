cmake_minimum_required(VERSION 3.20)

# The oldest macOS version the programs work on. Keep it in sync with cmake/triplets.
set(CMAKE_OSX_DEPLOYMENT_TARGET 12.0 CACHE STRING "Oldest supported macOS version")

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

if(APPLE)
	enable_language(OBJCXX)
	set(CMAKE_OBJCXX_STANDARD 20)
	set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
	set(CMAKE_OBJCXX_EXTENSIONS OFF)
	# Automatic reference counting
	add_compile_options("$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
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

find_package(Boost REQUIRED)
find_package(Opus CONFIG REQUIRED)
find_package(SimpleIni CONFIG REQUIRED)
find_package(GTest CONFIG REQUIRED)
find_package(Threads REQUIRED)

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

# Shared code, linked by both the app and the test suite. Everything listed
# here must build on every platform.
add_library(soundremote_core STATIC
	SoundRemote/Settings.cpp
	SoundRemote/audio/CapturePipe.cpp
	SoundRemote/audio/EncoderOpus.cpp
	SoundRemote/audio/SoxrResampler.cpp
	SoundRemote/common/Util.cpp
	SoundRemote/domain/Clients.cpp
	SoundRemote/domain/Devices.cpp
	SoundRemote/domain/Keystroke.cpp
	SoundRemote/network/NetUtil.cpp
	SoundRemote/network/Server.cpp
)

target_link_libraries(soundremote_core PUBLIC
	Boost::boost
	Opus::opus
	soxr::soxr
	SimpleIni::SimpleIni
	Threads::Threads
)

set(TEST_SOURCES
	Tests/CapturePipeTest.cpp
	Tests/ClientsTest.cpp
	Tests/DevicesTest.cpp
	Tests/EncoderOpusTest.cpp
	Tests/KeystrokeTest.cpp
	Tests/NetUtilTest.cpp
	Tests/PeriodicTimerTest.cpp
	Tests/ServerTest.cpp
	Tests/SettingsTest.cpp
	Tests/SoxrResamplerTest.cpp
	Tests/UtilTest.cpp
	Tests/header_tests/CapturePipeHTest.cpp
	Tests/header_tests/ClientsHTest.cpp
	Tests/header_tests/DevicesHTest.cpp
	Tests/header_tests/EncoderOpusHTest.cpp
	Tests/header_tests/KeystrokeHTest.cpp
	Tests/header_tests/NetDefinesHTest.cpp
	Tests/header_tests/NetUtilHTest.cpp
	Tests/header_tests/PortableInterfacesHTest.cpp
	Tests/header_tests/ServerHTest.cpp
	Tests/header_tests/SettingsHTest.cpp
	Tests/header_tests/SoxrResamplerHTest.cpp
	Tests/header_tests/UtilHTest.cpp
)

if(WIN32)
	enable_language(RC)

	target_sources(soundremote_core PRIVATE
		SoundRemote/audio/AudioUtil.cpp
		SoundRemote/platform/win/KeystrokeWin.cpp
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

	target_link_libraries(soundremote_core PUBLIC iphlpapi ws2_32)

	add_executable(SoundRemote WIN32
		SoundRemote/SoundRemoteApp.cpp
		SoundRemote/platform/win/AudioCapture.cpp
		SoundRemote/platform/win/DeviceEventListener.cpp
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
	)

	list(APPEND TEST_SOURCES
		Tests/WaveFormatUtilTest.cpp
		Tests/header_tests/AudioCaptureHTest.cpp
		Tests/header_tests/AudioUtilHTest.cpp
		Tests/header_tests/ControlsHTest.cpp
		Tests/header_tests/SoundRemoteAppHTest.cpp
		Tests/header_tests/UpdateCheckerHTest.cpp
	)
else()
	target_sources(soundremote_core PRIVATE SoundRemote/platform/UsKeyNames.cpp)

	# Everything except for the user interface. The platform branches below add to it.
	add_library(soundremote_app STATIC
		SoundRemote/app/AppServer.cpp
		SoundRemote/app/SnapshotDeviceEnumerator.cpp
	)
	target_link_libraries(soundremote_app PUBLIC soundremote_core)

	# The terminal version, for computers without a desktop. Must not depend on GUI libraries.
	add_executable(SoundRemote SoundRemote/app/TerminalMain.cpp)
	target_link_libraries(SoundRemote PRIVATE soundremote_app)
	install(TARGETS SoundRemote)

	# Adds the version with a window.
	function(add_gui)
		# Icons are built into the program
		set(ICONS_HEADER "#pragma once\n\nnamespace Icons {\n")
		foreach(icon IN ITEMS "app:SoundRemote.png" "soundOn:sound_on.ico" "soundOff:sound_off.ico")
			string(REPLACE ":" ";" icon "${icon}")
			list(GET icon 0 name)
			list(GET icon 1 file)
			set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ICONS_DIR}/${file}")
			file(READ "${ICONS_DIR}/${file}" bytes HEX)
			string(REGEX REPLACE "(..)" "0x\\1," bytes "${bytes}")
			string(APPEND ICONS_HEADER "inline constexpr unsigned char ${name}[] = {${bytes}};\n")
		endforeach()
		file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/icons.h"
			CONTENT "${ICONS_HEADER}}\n" @ONLY)

		add_executable(SoundRemote-gui
			SoundRemote/app/GuiMain.cpp
			SoundRemote/ui/wx/MainWindow.cpp
		)
		target_link_libraries(SoundRemote-gui PRIVATE soundremote_app)
	endfunction()
	set(ICONS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/SoundRemote/ui/resources/icons")

	list(APPEND TEST_SOURCES
		Tests/MacKeyMapTest.cpp
		Tests/SnapshotDeviceEnumeratorTest.cpp
	)

	if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
		# From the distribution, not vcpkg: the client library has to match the sound server.
		find_package(PkgConfig REQUIRED)
		pkg_check_modules(PULSE REQUIRED IMPORTED_TARGET libpulse)
		pkg_check_modules(XTEST REQUIRED IMPORTED_TARGET x11 xtst)
		pkg_check_modules(DBUS REQUIRED IMPORTED_TARGET dbus-1)
		# Keyboard shortcuts on Wayland. Optional: older distributions don't have libei.
		pkg_check_modules(LIBEI IMPORTED_TARGET libei-1.0 xkbcommon)
		if(NOT LIBEI_FOUND)
			message(STATUS "libei not found: only media and volume keys will work on Wayland")
		endif()

		target_sources(soundremote_app PRIVATE
			SoundRemote/platform/linux/DesktopMediaKeys.cpp
			SoundRemote/platform/linux/LinuxPlatform.cpp
			SoundRemote/platform/linux/MediaPlayers.cpp
			SoundRemote/platform/linux/PulseAudioCapture.cpp
			SoundRemote/platform/linux/PulseContext.cpp
			SoundRemote/platform/linux/PulseDeviceEnumerator.cpp
			SoundRemote/platform/linux/PulseVolume.cpp
			SoundRemote/platform/linux/SessionBus.cpp
			SoundRemote/platform/linux/X11KeystrokeInjector.cpp
		)
		target_link_libraries(soundremote_app PUBLIC
			PkgConfig::PULSE
			PkgConfig::XTEST
			PkgConfig::DBUS
		)
		if(LIBEI_FOUND)
			target_sources(soundremote_app PRIVATE
				SoundRemote/platform/linux/EiKeyboard.cpp
				SoundRemote/platform/linux/PortalKeystrokeInjector.cpp
				SoundRemote/platform/linux/RemoteDesktopPortal.cpp
			)
			target_link_libraries(soundremote_app PUBLIC PkgConfig::LIBEI)
			target_compile_definitions(soundremote_app PRIVATE SOUNDREMOTE_HAS_LIBEI)
			list(APPEND TEST_SOURCES Tests/EiKeyboardTest.cpp)
		endif()

		# The version with a window. Optional, so that a server doesn't need wxWidgets to build.
		# FindwxWidgets looks for wx-config only in CMAKE_FIND_ROOT_PATH, which the vcpkg toolchain
		# sets to its own directory. Find the one of the distribution first.
		find_program(wxWidgets_CONFIG_EXECUTABLE NAMES wx-config NO_CMAKE_FIND_ROOT_PATH)
		find_package(wxWidgets 3.2 COMPONENTS core base)
		if(wxWidgets_FOUND)
			add_gui()
			target_include_directories(SoundRemote-gui SYSTEM PRIVATE ${wxWidgets_INCLUDE_DIRS})
			target_compile_definitions(SoundRemote-gui PRIVATE ${wxWidgets_DEFINITIONS})
			target_compile_options(SoundRemote-gui PRIVATE ${wxWidgets_CXX_FLAGS})
			target_link_libraries(SoundRemote-gui PRIVATE ${wxWidgets_LIBRARIES})
			install(TARGETS SoundRemote-gui)
			install(FILES packaging/linux/SoundRemote-gui.desktop DESTINATION share/applications)
			install(FILES "${ICONS_DIR}/SoundRemote.png"
				DESTINATION share/icons/hicolor/256x256/apps RENAME soundremote.png)
		else()
			message(STATUS "wxWidgets not found: building only the terminal version")
		endif()

		list(APPEND TEST_SOURCES
			Tests/DesktopMediaKeysTest.cpp
			Tests/LinuxKeystrokeTest.cpp
		)
	else()
		target_sources(soundremote_app PRIVATE
			SoundRemote/platform/macos/CoreAudioCapture.mm
			SoundRemote/platform/macos/CoreAudioDeviceEnumerator.mm
			SoundRemote/platform/macos/CoreAudioUtil.mm
			SoundRemote/platform/macos/MacKeystrokeInjector.mm
			SoundRemote/platform/macos/MacPlatform.mm
			SoundRemote/platform/macos/ProcessTap.mm
		)
		target_link_libraries(soundremote_app PUBLIC
			"-framework AppKit"
			"-framework ApplicationServices"
			"-framework AVFoundation"
			"-framework Carbon"
			"-framework CoreAudio"
			"-framework Foundation"
			"-framework IOKit"
		)

		set(MACOS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos")
		foreach(program IN ITEMS app terminal)
			set(BUNDLE_ID "io.github.soundremote.server.${program}")
			configure_file("${MACOS_DIR}/Info.plist.in"
				"${CMAKE_CURRENT_BINARY_DIR}/generated/Info-${program}.plist" @ONLY)
		endforeach()

		# The reasons for the permission requests have to be in the program itself, as it isn't in
		# a bundle. Signing with "-" means without a certificate. It has to be done after linking.
		target_link_options(SoundRemote PRIVATE
			"LINKER:-sectcreate,__TEXT,__info_plist,${CMAKE_CURRENT_BINARY_DIR}/generated/Info-terminal.plist")
		add_custom_command(TARGET SoundRemote POST_BUILD
			COMMAND codesign --force --sign - "$<TARGET_FILE:SoundRemote>" VERBATIM)

		# The version with a window, SoundRemote.app. wxWidgets comes from vcpkg and is linked
		# statically, so the app works on computers without it.
		find_package(wxWidgets CONFIG REQUIRED)
		add_gui()
		set(MACOS_ICON "${MACOS_DIR}/SoundRemote.icns")
		target_sources(SoundRemote-gui PRIVATE "${MACOS_ICON}")
		set_source_files_properties("${MACOS_ICON}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
		set_target_properties(SoundRemote-gui PROPERTIES
			MACOSX_BUNDLE ON
			MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/generated/Info-app.plist"
			OUTPUT_NAME SoundRemote
		)
		target_link_libraries(SoundRemote-gui PRIVATE wx::core wx::base)
		add_custom_command(TARGET SoundRemote-gui POST_BUILD
			COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:SoundRemote-gui>" VERBATIM)
		install(TARGETS SoundRemote-gui BUNDLE DESTINATION .)

		list(APPEND TEST_SOURCES
			Tests/CoreAudioTest.mm
		)
	endif()
endif()

enable_testing()

add_executable(Tests ${TEST_SOURCES})

target_include_directories(Tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Tests")

if(WIN32)
	target_compile_definitions(Tests PRIVATE _CONSOLE)
endif()

target_link_libraries(Tests PRIVATE
	soundremote_core
	GTest::gmock_main
)

if(NOT WIN32)
	target_link_libraries(Tests PRIVATE soundremote_app)
endif()

add_test(NAME Tests COMMAND Tests)
