#pragma once
#include <cstdint>

#include "gpu/ext.h"

// The anti-aliasing option: see smaa.cpp.
namespace smaa {

extern uint32_t g_mode;  // 0 off, 1 SMAA; kept in the settings file
// the frame about to be shown (readable), smoothed: a picture to show in its place, or null
ID3D12Resource* Frame(gpu::Context& c, ID3D12Resource* src, DXGI_FORMAT& fmt);

}  // namespace smaa
