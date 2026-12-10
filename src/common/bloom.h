#pragma once
#include <cstdint>

// The bloom option: see bloom.cpp.
namespace bloom {

extern uint32_t g_level;  // 0 off, 1 original, 2 high, 3 very high; kept in the settings file
void Init();              // GameInfo::init

}  // namespace bloom
