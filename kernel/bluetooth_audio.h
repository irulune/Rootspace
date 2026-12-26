// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace rootspace::trap { struct Sys; }

namespace rootspace::bluetooth::audio {

void init();
void reset_after_fork();
bool call(const char* path, int number, const uint64_t* args, trap::Sys* result);
void closed(int fd);

}  // namespace rootspace::bluetooth::audio
