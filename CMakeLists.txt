cmake_minimum_required(VERSION 3.26)

set(PLATFORM "" CACHE STRING "Target platform: macos, linux, windows, ios or android")
set(ARCH "" CACHE STRING "Target architecture: arm64, x64, aarch64 or arm64-v8a")
if(NOT PLATFORM OR NOT ARCH)
	message(FATAL_ERROR "Configure with -DPLATFORM=<macos|linux|windows|ios|android> -DARCH=<arm64|x64|aarch64|arm64-v8a>")
endif()

set(GMC_MOBILE OFF)
if(PLATFORM STREQUAL "macos")
	set(CMAKE_OSX_ARCHITECTURES arm64)
	set(CMAKE_OSX_DEPLOYMENT_TARGET 14.0)
elseif(PLATFORM STREQUAL "ios")
	set(GMC_MOBILE ON)
	set(CMAKE_SYSTEM_NAME iOS)
	set(CMAKE_OSX_DEPLOYMENT_TARGET 18.0)
	set(CMAKE_OSX_ARCHITECTURES arm64)
elseif(PLATFORM STREQUAL "android")
	set(GMC_MOBILE ON)
	set(CMAKE_SYSTEM_NAME Android)
	set(CMAKE_SYSTEM_VERSION 30)
	set(CMAKE_ANDROID_ARCH_ABI arm64-v8a)
	set(CMAKE_ANDROID_STL_TYPE c++_static)
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

file(READ src/GMCVersion.h version)
string(REGEX MATCH "GMC_PLUGIN_VERSION_MAJOR[ ]+([0-9]+)" _tmp ${version})
set(VERSION_MAJOR "${CMAKE_MATCH_1}")
string(REGEX MATCH "GMC_PLUGIN_VERSION_MINOR[ ]+([0-9]+)" _tmp ${version})
set(VERSION_MINOR "${CMAKE_MATCH_1}")
string(REGEX MATCH "GMC_PLUGIN_VERSION_PATCH[ ]+([0-9]+)" _tmp ${version})
set(VERSION_PATCH "${CMAKE_MATCH_1}")

project(vpx_gmc_plugin VERSION "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}" LANGUAGES C CXX)

find_package(Git QUIET)
set(GMC_PLUGIN_SHA "unknown")
if(GIT_FOUND)
	execute_process(COMMAND "${GIT_EXECUTABLE}" describe --always --dirty --exclude=* --abbrev=7
		WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" OUTPUT_VARIABLE GIT_SHA OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE GIT_RESULT)
	if(GIT_RESULT EQUAL 0)
		set(GMC_PLUGIN_SHA "${GIT_SHA}")
	endif()
endif()
file(STRINGS platforms/config.sh GODOT_TAG REGEX "^GODOT_TAG=")
string(REPLACE "GODOT_TAG=" "" GODOT_TAG "${GODOT_TAG}")
file(GLOB GODOT_PATCHES platforms/patches/godot/*.patch)
list(LENGTH GODOT_PATCHES GODOT_PATCH_COUNT)
message(STATUS "GMC plugin ${PROJECT_VERSION} (${GMC_PLUGIN_SHA}), Godot ${GODOT_TAG} with ${GODOT_PATCH_COUNT} patches")
if(APPLE)
	enable_language(OBJCXX)
endif()

if(NOT EXISTS "${CMAKE_SOURCE_DIR}/third-party/include/plugins/VPXPlugin.h" OR NOT EXISTS "${CMAKE_SOURCE_DIR}/third-party/include/godot/gdextension_interface.h")
	message(FATAL_ERROR "External dependencies not found, run platforms/${PLATFORM}-${ARCH}/external.sh first")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(WIN32)
	add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
endif()
find_package(Threads REQUIRED)

set(PLUGIN_SOURCES
	src/Audio.cpp
	src/Bcp.cpp
	src/Controller.cpp
	src/Displays.cpp
	src/GodotHost.cpp
	src/GMCPlugin.cpp)

set(RUNTIME_DIR "${CMAKE_SOURCE_DIR}/third-party/runtime-libs/${PLATFORM}-${ARCH}")
set(STAGE_DIR "${CMAKE_BINARY_DIR}/gmc")

if(GMC_MOBILE)
	# One library that holds the plugin and Godot, which VPX's library links and its application packages: libGMCPlugin.so
	# on Android, GMCPlugin.framework on iOS. It exports the plugin's two entry points and nothing else, so the FreeType,
	# HarfBuzz, zlib and others that Godot bundles stay apart from the copies VPX links.
	set(GODOT_LIBRARY "${RUNTIME_DIR}/libgodot.a")
	add_library(GMCPlugin SHARED ${PLUGIN_SOURCES})
	target_compile_definitions(GMCPlugin PRIVATE GMC_STATIC_GODOT)
	set_target_properties(GMCPlugin PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
	if(ANDROID)
		set(GODOT_SYSTEM_LIBS OpenSLES EGL android log z dl camera2ndk mediandk m)
		target_link_libraries(GMCPlugin PRIVATE "${GODOT_LIBRARY}" ${GODOT_SYSTEM_LIBS})
		target_link_options(GMCPlugin PRIVATE -Wl,--exclude-libs,ALL -Wl,-Bsymbolic -Wl,--gc-sections -Wl,--no-undefined -s)
	else()
		file(WRITE "${CMAKE_BINARY_DIR}/exports.txt" "_GMCPluginLoad\n_GMCPluginUnload\n")
		target_link_libraries(GMCPlugin PRIVATE "${GODOT_LIBRARY}")
		target_link_options(GMCPlugin PRIVATE "-Wl,-exported_symbols_list,${CMAKE_BINARY_DIR}/exports.txt" -Wl,-dead_strip)
		set_target_properties(GMCPlugin PROPERTIES
			FRAMEWORK TRUE
			MACOSX_FRAMEWORK_IDENTIFIER "org.vpinball.gmcplugin"
			MACOSX_FRAMEWORK_BUNDLE_VERSION "${PROJECT_VERSION}"
			MACOSX_FRAMEWORK_SHORT_VERSION_STRING "${PROJECT_VERSION}"
			XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED NO)
	endif()
else()
	add_library(GMCPlugin MODULE ${PLUGIN_SOURCES})
	set_target_properties(GMCPlugin PROPERTIES PREFIX "" OUTPUT_NAME "plugin-gmc")
	target_link_libraries(GMCPlugin PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
	if(APPLE)
		set_target_properties(GMCPlugin PROPERTIES SUFFIX ".dylib")
		set(GODOT_LIBRARY "${RUNTIME_DIR}/libgodot.dylib")
	elseif(WIN32)
		target_link_libraries(GMCPlugin PRIVATE ws2_32)
		set(GODOT_LIBRARY "${RUNTIME_DIR}/libgodot.dll")
	else()
		set(GODOT_LIBRARY "${RUNTIME_DIR}/libgodot.so")
	endif()
endif()
target_compile_definitions(GMCPlugin PRIVATE
	GMC_PLUGIN_SHA="${GMC_PLUGIN_SHA}"
	GMC_GODOT_TAG="${GODOT_TAG}"
	GMC_GODOT_PATCHES="${GODOT_PATCH_COUNT}")
if(WIN32)
	enable_language(RC)
	target_sources(GMCPlugin PRIVATE src/GMCPlugin.rc)
endif()
configure_file(src/plugin.cfg.in "${CMAKE_BINARY_DIR}/plugin.cfg" @ONLY)
target_include_directories(GMCPlugin PRIVATE
	"${CMAKE_SOURCE_DIR}/src"
	"${CMAKE_SOURCE_DIR}/third-party/include"
	"${CMAKE_SOURCE_DIR}/third-party/include/godot")
if(NOT EXISTS "${GODOT_LIBRARY}")
	message(FATAL_ERROR "${GODOT_LIBRARY} not found, run platforms/${PLATFORM}-${ARCH}/external.sh first")
endif()

if(NOT GMC_MOBILE OR ANDROID)
	add_executable(host_test tests/host_test.cpp src/Bcp.cpp src/GodotHost.cpp)
	target_include_directories(host_test PRIVATE "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/third-party/include/godot")
	target_link_libraries(host_test PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
	if(ANDROID)
		target_compile_definitions(host_test PRIVATE GMC_STATIC_GODOT)
		target_link_libraries(host_test PRIVATE "${GODOT_LIBRARY}" ${GODOT_SYSTEM_LIBS})
	endif()
	if(APPLE)
		target_link_libraries(host_test PRIVATE objc)
	endif()
	if(WIN32)
		target_link_libraries(host_test PRIVATE ws2_32)
	endif()
endif()

if(GMC_MOBILE)
	if(ANDROID)
		set(PLUGIN_STAGE_COMMAND copy "$<TARGET_FILE:GMCPlugin>" "${STAGE_DIR}/")
	else()
		set(PLUGIN_STAGE_COMMAND copy_directory "$<TARGET_BUNDLE_DIR:GMCPlugin>" "${STAGE_DIR}/GMCPlugin.framework")
	endif()
	add_custom_target(gmc ALL
		COMMAND "${CMAKE_COMMAND}" -E rm -rf "${STAGE_DIR}"
		COMMAND "${CMAKE_COMMAND}" -E make_directory "${STAGE_DIR}/licenses"
		COMMAND "${CMAKE_COMMAND}" -E ${PLUGIN_STAGE_COMMAND}
		COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/src/vpx-static-plugin.cmake" "${STAGE_DIR}/"
		COMMAND "${CMAKE_COMMAND}" -E make_directory "${STAGE_DIR}/assets"
		COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/scripts/vpx-bcp.vbs" "${CMAKE_SOURCE_DIR}/scripts/vpx-bcp.LICENSE" "${STAGE_DIR}/assets/"
		COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/LICENSE" "${STAGE_DIR}/licenses/license.txt"
		COMMAND "${CMAKE_COMMAND}" -E copy_directory "${RUNTIME_DIR}/licenses" "${STAGE_DIR}/licenses"
		COMMENT "Staging the gmc plugin library at ${STAGE_DIR}"
		VERBATIM)
else()
	add_custom_target(gmc ALL
		COMMAND "${CMAKE_COMMAND}" -E rm -rf "${STAGE_DIR}"
		COMMAND "${CMAKE_COMMAND}" -E make_directory "${STAGE_DIR}/licenses"
		COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_BINARY_DIR}/plugin.cfg" "$<TARGET_FILE:GMCPlugin>" "${GODOT_LIBRARY}" "${STAGE_DIR}/"
		COMMAND "${CMAKE_COMMAND}" -E make_directory "${STAGE_DIR}/assets"
		COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/scripts/vpx-bcp.vbs" "${CMAKE_SOURCE_DIR}/scripts/vpx-bcp.LICENSE" "${STAGE_DIR}/assets/"
		COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/LICENSE" "${STAGE_DIR}/licenses/license.txt"
		COMMAND "${CMAKE_COMMAND}" -E copy_directory "${RUNTIME_DIR}/licenses" "${STAGE_DIR}/licenses"
		COMMENT "Staging gmc plugin folder at ${STAGE_DIR}"
		VERBATIM)
endif()
add_dependencies(gmc GMCPlugin)
