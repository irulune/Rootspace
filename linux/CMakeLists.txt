# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.22)
project(rootspace_linux LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_compile_options(-O2 -Wall -Wextra -Wno-unused-parameter)

# Host-side display/input relay (Android NDK arm64-v8a -> liblinuxdisplay.so)
add_executable(rootspace-linux-display display/rootspace-linux-display.c display/audio-relay.c)
target_include_directories(rootspace-linux-display PRIVATE .)
target_link_options(rootspace-linux-display PRIVATE -fPIE -pie)
target_link_libraries(rootspace-linux-display PRIVATE pthread)

# Guest-side console + Xvfb/XTest bridge (glibc arm64 -> liblinuxbridge.so)
option(BUILD_LINUX_BRIDGE "Build guest-side glibc bridge binary" OFF)
if(BUILD_LINUX_BRIDGE)
  add_executable(rootspace-linux-bridge guest/rootspace-linux-bridge.c guest/rootspace-logind.c)
  target_include_directories(rootspace-linux-bridge PRIVATE .)
  target_link_libraries(rootspace-linux-bridge PRIVATE pthread dl)
endif()
