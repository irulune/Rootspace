# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.22)
project(idroid_linux LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_compile_options(-O2 -Wall -Wextra -Wno-unused-parameter)

# Host-side display/input relay (Android NDK arm64-v8a -> liblinuxdisplay.so)
add_executable(idroid-linux-display display/idroid-linux-display.c)
target_include_directories(idroid-linux-display PRIVATE .)
target_link_options(idroid-linux-display PRIVATE -fPIE -pie)
target_link_libraries(idroid-linux-display PRIVATE pthread)

# Guest-side console + Xvfb/XTest bridge (glibc arm64 -> liblinuxbridge.so)
option(BUILD_LINUX_BRIDGE "Build guest-side glibc bridge binary" OFF)
if(BUILD_LINUX_BRIDGE)
  add_executable(idroid-linux-bridge guest/idroid-linux-bridge.c)
  target_include_directories(idroid-linux-bridge PRIVATE .)
  target_link_libraries(idroid-linux-bridge PRIVATE pthread dl)
endif()
