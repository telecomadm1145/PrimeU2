cmake_minimum_required(VERSION 3.21)
project(PrimU LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(PRIMU_ENABLE_GDB_STUB "Wait for a GDB connection on startup" OFF)

file(GLOB PRIMU_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/PrimU/*.cpp)
# stdafx.cpp only exists for MSVC precompiled headers.
list(FILTER PRIMU_SOURCES EXCLUDE REGEX "/stdafx\\.cpp$")

if(ANDROID)
  # Android: the app is libmain.so, loaded by SDL's Java SDLActivity.
  add_library(PrimU SHARED ${PRIMU_SOURCES})
  set_target_properties(PrimU PROPERTIES OUTPUT_NAME main)
else()
  add_executable(PrimU ${PRIMU_SOURCES})
endif()
target_include_directories(PrimU PRIVATE ${CMAKE_SOURCE_DIR}/PrimU)

# Header-only ELFIO lives next to the bundled Windows unicorn/capstone headers
# in include/. Expose only ELFIO so a system unicorn/capstone is not shadowed.
set(PRIMU_TP_INCLUDE ${CMAKE_BINARY_DIR}/thirdparty_include)
file(MAKE_DIRECTORY ${PRIMU_TP_INCLUDE})
file(COPY ${CMAKE_SOURCE_DIR}/include/elfio DESTINATION ${PRIMU_TP_INCLUDE})
target_include_directories(PrimU PRIVATE ${PRIMU_TP_INCLUDE})

if(PRIMU_ENABLE_GDB_STUB)
  target_compile_definitions(PrimU PRIVATE ENABLE_GDB_STUB)
endif()

find_package(Threads REQUIRED)
target_link_libraries(PrimU PRIVATE Threads::Threads)

if(WIN32)
  # Bundled prebuilt Unicorn (1.x-era build, kept on purpose: 2.1 measured
  # slower) and Capstone.
  target_include_directories(PrimU PRIVATE ${CMAKE_SOURCE_DIR}/include)
  target_link_libraries(PrimU PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/unicorn.lib
    ${CMAKE_SOURCE_DIR}/lib/capstone.lib
    ws2_32)
  target_compile_definitions(PrimU PRIVATE WIN32 _CONSOLE UNICODE _UNICODE
    _CRT_SECURE_NO_WARNINGS
    NOMINMAX)
  if(MSVC)
    target_compile_options(PrimU PRIVATE /utf-8 /MP)
  endif()
  find_package(SDL2 CONFIG REQUIRED)
  # Console app with our own main(): do not link SDL2main.
  target_link_libraries(PrimU PRIVATE SDL2::SDL2)
  file(GLOB PRIMU_DLLS ${CMAKE_SOURCE_DIR}/lib/*.dll)
  add_custom_command(TARGET PrimU POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PRIMU_DLLS}
            $<TARGET_FILE_DIR:PrimU>)
elseif(ANDROID)
  # Dependencies are built from source (see android/fetch-deps.sh).
  set(PRIMU_ANDROID_DEPS ${CMAKE_SOURCE_DIR}/android/deps CACHE PATH
      "Directory holding SDL2, unicorn and capstone sources")
  set(SDL_STATIC OFF CACHE BOOL "" FORCE)
  set(SDL_SHARED ON CACHE BOOL "" FORCE)
  add_subdirectory(${PRIMU_ANDROID_DEPS}/SDL2 ${CMAKE_BINARY_DIR}/sdl2 EXCLUDE_FROM_ALL)
  set(UNICORN_ARCH arm CACHE STRING "" FORCE)
  set(UNICORN_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(BUILD_SHARED_LIBS OFF)
  add_subdirectory(${PRIMU_ANDROID_DEPS}/unicorn ${CMAKE_BINARY_DIR}/unicorn EXCLUDE_FROM_ALL)
  set(CAPSTONE_ARCHITECTURE_DEFAULT OFF CACHE BOOL "" FORCE)
  set(CAPSTONE_ARM_SUPPORT ON CACHE BOOL "" FORCE)
  set(CAPSTONE_BUILD_SHARED OFF CACHE BOOL "" FORCE)
  set(CAPSTONE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(CAPSTONE_BUILD_CSTOOL OFF CACHE BOOL "" FORCE)
  add_subdirectory(${PRIMU_ANDROID_DEPS}/capstone ${CMAKE_BINARY_DIR}/capstone EXCLUDE_FROM_ALL)
  target_include_directories(PrimU PRIVATE
    ${PRIMU_ANDROID_DEPS}/unicorn/include
    ${PRIMU_ANDROID_DEPS}/capstone/include)
  target_link_libraries(PrimU PRIVATE SDL2::SDL2 unicorn capstone-static
    android log)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(UNICORN REQUIRED IMPORTED_TARGET unicorn)
  pkg_check_modules(CAPSTONE REQUIRED IMPORTED_TARGET capstone)
  find_package(SDL2 REQUIRED)
  target_link_libraries(PrimU PRIVATE PkgConfig::UNICORN PkgConfig::CAPSTONE
    SDL2::SDL2)
  # Note: distro unicorn packages are 2.x. The Windows build stays on the
  # bundled 1.x-era library because 2.1 measured slower; for performance work
  # on Linux, point PKG_CONFIG_PATH at a unicorn 1.x build.
endif()

configure_file(${CMAKE_SOURCE_DIR}/PrimU/syscalls_sdk.json
  ${CMAKE_BINARY_DIR}/syscalls_sdk.json COPYONLY)
