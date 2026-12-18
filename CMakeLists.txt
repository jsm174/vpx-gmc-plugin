cmake_minimum_required(VERSION 3.26)

set(PLATFORM "" CACHE STRING "Target platform: macos, linux or windows")
set(ARCH "" CACHE STRING "Target architecture: arm64, x64, aarch64 or x86")
if(NOT PLATFORM OR NOT ARCH)
	message(FATAL_ERROR "Configure with -DPLATFORM=<macos|linux|windows> -DARCH=<arm64|x64|aarch64|x86>")
endif()

if(PLATFORM STREQUAL "macos")
	if(ARCH STREQUAL "arm64")
		set(CMAKE_OSX_ARCHITECTURES arm64)
	else()
		set(CMAKE_OSX_ARCHITECTURES x86_64)
	endif()
	set(CMAKE_OSX_DEPLOYMENT_TARGET 14.0)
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

add_library(GMCPlugin MODULE ${PLUGIN_SOURCES})
set_target_properties(GMCPlugin PROPERTIES PREFIX "" OUTPUT_NAME "plugin-gmc")
target_include_directories(GMCPlugin PRIVATE
	"${CMAKE_SOURCE_DIR}/src"
	"${CMAKE_SOURCE_DIR}/third-party/include"
	"${CMAKE_SOURCE_DIR}/third-party/include/godot")
target_link_libraries(GMCPlugin PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
if(APPLE)
	set_target_properties(GMCPlugin PROPERTIES SUFFIX ".dylib")
	set(GODOT_LIBRARY "${CMAKE_SOURCE_DIR}/third-party/runtime-libs/${PLATFORM}-${ARCH}/libgodot.dylib")
elseif(WIN32)
	target_link_libraries(GMCPlugin PRIVATE ws2_32)
	set(GODOT_LIBRARY "${CMAKE_SOURCE_DIR}/third-party/runtime-libs/${PLATFORM}-${ARCH}/libgodot.dll")
else()
	set(GODOT_LIBRARY "${CMAKE_SOURCE_DIR}/third-party/runtime-libs/${PLATFORM}-${ARCH}/libgodot.so")
endif()
if(NOT EXISTS "${GODOT_LIBRARY}")
	message(FATAL_ERROR "${GODOT_LIBRARY} not found, run platforms/${PLATFORM}-${ARCH}/external.sh first")
endif()

add_executable(host_test tools/host_test.cpp src/Bcp.cpp src/GodotHost.cpp)
target_include_directories(host_test PRIVATE "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/third-party/include/godot")
target_link_libraries(host_test PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
if(APPLE)
	target_link_libraries(host_test PRIVATE objc)
endif()
if(WIN32)
	target_link_libraries(host_test PRIVATE ws2_32)
endif()

set(STAGE_DIR "${CMAKE_BINARY_DIR}/gmc")
add_custom_target(gmc ALL
	COMMAND "${CMAKE_COMMAND}" -E rm -rf "${STAGE_DIR}"
	COMMAND "${CMAKE_COMMAND}" -E make_directory "${STAGE_DIR}/licenses"
	COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/src/plugin.cfg" "$<TARGET_FILE:GMCPlugin>" "${GODOT_LIBRARY}" "${STAGE_DIR}/"
	COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/scripts/vpx-bcp.vbs" "${CMAKE_SOURCE_DIR}/scripts/vpx-bcp.LICENSE" "${STAGE_DIR}/"
	COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/LICENSE" "${STAGE_DIR}/licenses/license.txt"
	COMMENT "Staging gmc plugin folder at ${STAGE_DIR}"
	VERBATIM)
add_dependencies(gmc GMCPlugin)
