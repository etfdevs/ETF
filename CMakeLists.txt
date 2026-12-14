cmake_minimum_required(VERSION 3.15 FATAL_ERROR)

# read version from VERSION.txt
file(READ "${CMAKE_SOURCE_DIR}/VERSION.txt" version_content)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/VERSION.txt")

string(REGEX MATCH "VERSION_MAJOR ([0-9]+)" _major_match "${version_content}")
set(VERSION_MAJOR "${CMAKE_MATCH_1}")
string(REGEX MATCH "VERSION_MINOR ([0-9]+)" _minor_match "${version_content}")
set(VERSION_MINOR "${CMAKE_MATCH_1}")
string(REGEX MATCH "VERSION_PATCH ([0-9]+)" _patch_match "${version_content}")
set(VERSION_PATCH "${CMAKE_MATCH_1}")
string(REGEX MATCH "VERSION_COMPAT ([0-9]+)" _compat_match "${version_content}")
set(VERSION_COMPAT "${CMAKE_MATCH_1}")

if(NOT VERSION_COMPAT MATCHES "^[0-9]+$")
	message(FATAL_ERROR "VERSION.txt is missing a valid VERSION_COMPAT")
endif()

# this must be setup before project() is called
if (UNIX AND NOT APPLE)
	option(USE_CLANG "Use Clang as the compiler instead of GCC" OFF)

	if(USE_CLANG)
		find_program(CLANG_C_EXECUTABLE clang)
		find_program(CLANG_CXX_EXECUTABLE clang++)

		if(CLANG_C_EXECUTABLE AND CLANG_CXX_EXECUTABLE)
			set(CMAKE_C_COMPILER ${CLANG_C_EXECUTABLE})
			set(CMAKE_CXX_COMPILER ${CLANG_CXX_EXECUTABLE})
		else()
			message("Unable to find Clang, using default compiler")
		endif()
	endif()
endif()

project(etf VERSION "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}" HOMEPAGE_URL "etfgame.com" LANGUAGES C)
set(CMAKE_C_STANDARD 11)

# provide individual options too in case a compiler only supports some sanitizers
option(USE_SANITIZERS "Enable address, leak and undefined behavior sanitizers on supported compilers" OFF)
option(USE_ASAN "Enable address sanitizer on supported compilers" OFF)
option(USE_LSAN "Enable leak sanitizer on supported compilers" OFF)
option(USE_UBSAN "Enable undefined behavior sanitizer on supported compilers" OFF)

option(USE_BOTS "Enable Omni-Bot Support" OFF)
option(ETF_BUILD_TESTS "Build standalone ETF pmove/weapon tests" OFF)

if(USE_BOTS)
	enable_language(CXX)
	set(CMAKE_CXX_STANDARD 14)
	set(BOT_INCLUDE_PATH "" CACHE STRING "Path to Omni-Bot development folder")
endif()

# provide options for Visual Studio to automatically setup debugger paths
if (CMAKE_GENERATOR MATCHES "Visual Studio")
	set(ET_PATH "" CACHE STRING "Path to ET installation used during development")
	set(ET_EXE_NAME "" CACHE STRING "Name of the engine for launching the game (ET.exe, etl.exe, ETe.exe etc.)")
endif ()

set(CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")

include(PlatformDetails)
include(CompilerOptions)
include(VersionDescription)
include(SourceGroup)
include(SetupSanitizers)

get_version_description(ETF_GAME_VERSION)

# A build is a release only when the tree is clean at the matching v<release>
# tag. Everything else is a development build of the next release, but keeps
# the same compatibility epoch so local client/server testing still works.
if(ETF_GAME_VERSION_IS_RELEASE)
	set(ETF_RELEASE_VERSION "${CMAKE_PROJECT_VERSION}")
	set(ETF_CHANNEL "stable")
else()
	set(ETF_RELEASE_VERSION "${CMAKE_PROJECT_VERSION}-dev")
	set(ETF_CHANNEL "dev")
endif()
set(ETF_GAME_VERSION "${ETF_RELEASE_VERSION}")

set(BASE_DIR "${CMAKE_PROJECT_NAME}")
set(BASE_DIR_PATH "${CMAKE_BINARY_DIR}/${BASE_DIR}")
file(MAKE_DIRECTORY "${BASE_DIR_PATH}")

configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.json.in"
		"${BASE_DIR_PATH}/version.json" @ONLY)

if (USE_SANITIZERS)
	set(USE_ASAN ON CACHE BOOL "Enable address sanitizer" FORCE)

	# don't enable these on MSVC as they are not supported
	if (NOT CMAKE_C_COMPILER_ID MATCHES "MSVC")
		set(USE_LSAN ON CACHE BOOL "Enable leak sanitizer" FORCE)
		set(USE_UBSAN ON CACHE BOOL "Enable undefined behavior sanitizer" FORCE)
	endif ()
endif ()

if (USE_ASAN OR USE_LSAN OR USE_UBSAN)
	setup_sanitizers()
endif ()

create_compiler_opts(cxx_compiler_opts WARN 3 DEFINE 
#	GAME_NAME="${CMAKE_PROJECT_NAME}" 
	GAME_URL="${CMAKE_PROJECT_HOMEPAGE_URL}" 
	ETF_GAME_VERSION="${ETF_GAME_VERSION}"
	ETF_RELEASE_VERSION="${ETF_RELEASE_VERSION}"
	ETF_COMPAT_VERSION=${VERSION_COMPAT}
	ETF_BUILD_ID="${ETF_GAME_VERSION_COMMIT_HASH_SHORT}"
	ETF_IS_RELEASE=${ETF_GAME_VERSION_IS_RELEASE}
	GIT_COMMIT_HASH="${ETF_GAME_VERSION_COMMIT_HASH}"
	GIT_COMMIT_HASH_SHORT="${ETF_GAME_VERSION_COMMIT_HASH_SHORT}"
)
create_compiler_opts(cxx_compiler_opts_w0 WARN 0)

# need to re-set these again for git_version.h since it can't read compiler opts
# we still need to set compiler opts for the stuff in bg_public.h though
set(GAME_NAME "${CMAKE_PROJECT_NAME}")
set(GAME_URL "${CMAKE_PROJECT_HOMEPAGE_URL}")

configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/git_version.h.in"
		"${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/git_version.h" @ONLY)

add_subdirectory(deps/cJSON)

target_link_libraries(cJSON PRIVATE cxx_compiler_opts_w0)

# setup directories for IDEs that use them (Visual Studio, XCode...)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(GLOBAL PROPERTY PREDEFINED_TARGETS_FOLDER CMake)

set(BUNDLED_TARGETS_FOLDER Bundled)
set(PACKING_TARGETS_FOLDER Package)

set_target_properties(cJSON
                      PROPERTIES FOLDER ${BUNDLED_TARGETS_FOLDER})

add_subdirectory(code/cgame)
add_subdirectory(code/game)
add_subdirectory(code/ui_new)
#add_subdirectory(assets)

if(ETF_BUILD_TESTS)
	enable_testing()
	add_subdirectory(tests)
endif()

# We use a 'stamp' file as the OUTPUT so CMake can track dependencies
set(PK3_STAMP "${BASE_DIR_PATH}/pk3_timestamp.stamp")

add_custom_command(
    OUTPUT ${PK3_STAMP}
    COMMAND ${CMAKE_COMMAND}
		-DBASE_DIR=${BASE_DIR}
		-DBASE_DIR_PATH=${BASE_DIR_PATH}
        -DCGAME_FILE=$<TARGET_FILE:cgame>
		-DUI_FILE=$<TARGET_FILE:ui>
		-DVERSION_FILE=${BASE_DIR_PATH}/version.json
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pk3_helper.cmake"
    # Create the stamp file so CMake knows we finished successfully
    COMMAND ${CMAKE_COMMAND} -E touch ${PK3_STAMP}
    DEPENDS cgame ui
    VERBATIM
)

add_custom_target(mod_pk3 ALL DEPENDS ${PK3_STAMP})

set_target_properties(mod_pk3 PROPERTIES FOLDER ${PACKING_TARGETS_FOLDER})

# set cgame as startup project in Visual Studio
if(MSVC_IDE)
	set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT cgame)
endif()
