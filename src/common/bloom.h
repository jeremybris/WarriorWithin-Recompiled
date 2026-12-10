#pragma once
#include <cstdint>

// The bloom and soft focus options: see bloom.cpp.
namespace bloom {

extern uint32_t g_level;  // 0 off, 1 original, 2 high, 3 very high; kept in the settings file
extern bool g_soft_focus;  // the blurred copy of the picture laid over it; kept in the settings file
void Init();              // GameInfo::init

}  // namespace bloom
