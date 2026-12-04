# Cross-compile for 32-bit ARM Linux (armhf), e.g. on Ubuntu:
#   sudo dpkg --add-architecture armhf   (plus an armhf apt source)
#   sudo apt-get install g++-arm-linux-gnueabihf libsdl2-dev:armhf \
#        libcapstone-dev:armhf libunicorn-dev:armhf
#   cmake -S . -B build-armhf -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/armhf-linux.cmake
# Run on an ARM32 device, or on any Linux host with qemu-user:
#   qemu-arm -L /usr/arm-linux-gnueabihf build-armhf/PrimU
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_C_COMPILER arm-linux-gnueabihf-gcc)
set(CMAKE_CXX_COMPILER arm-linux-gnueabihf-g++)
set(CMAKE_FIND_ROOT_PATH /usr/arm-linux-gnueabihf /usr/lib/arm-linux-gnueabihf)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(ENV{PKG_CONFIG_LIBDIR} /usr/lib/arm-linux-gnueabihf/pkgconfig:/usr/share/pkgconfig)
if(NOT SDL2_DIR AND EXISTS /usr/lib/arm-linux-gnueabihf/cmake/SDL2)
  set(SDL2_DIR /usr/lib/arm-linux-gnueabihf/cmake/SDL2 CACHE PATH "")
endif()
