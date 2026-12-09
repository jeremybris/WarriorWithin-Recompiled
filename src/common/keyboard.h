#pragma once
#include <cstdint>

#include "core/input.h"

namespace keyboard {

// GameInfo::message: follows the keys the game window gets
bool Message(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result);
// GameInfo::pad: adds the held keys to the controller on port 1
void Pad(int port, input::Pad& pad);

}  // namespace keyboard
