// The bloom option (bloom in the settings file: 0 off, 1 original, 2 high, 3 very high) and the soft focus option
// (soft_focus).
//
// The game's bloom, each frame after the scene is drawn (640x480, target S):
//   S is halved six times, 320x240 down to 10x7, and the four smallest sizes are blurred. Every one of those
//   pictures is a rectangle of ONE 640x480 surface, the atlas, read back through textures laid over parts of its
//   memory. One additive draw (blend ONE, ONE) over S then reads the 80x60, 40x30, 20x15 and 10x7 rectangles.
// The same surface is also used whole, before that, for a copy of the scene that other effects read (heat haze), and
// that copy has to stay at the render resolution. So the bloom's draws get a copy of the atlas of their own, at the
// option's size:
//   off        the bloom's draws are left out
//   original   the atlas at the console's size, whatever the render resolution
//   high       twice the console's size
//   very_high  four times
// A second effect follows the bloom, a soft focus: S is halved to 320x240, 160x120 and 80x60 in targets of their own,
// blurred, and the 160x120 picture is blended over S by alpha (SRC_ALPHA, INV_SRC_ALPHA), for a hazy look.
// soft_focus = false leaves that last draw out and the picture stays sharp.
// hud_opacity fades the HUD (the medallion with health, sand and time powers), which the game draws last: see Hud.
// Nothing here knows the atlas's address: it is the 640 wide target, without a depth buffer, that the game draws
// into with screen space quads carrying four sets of texture coordinates (the blur's taps).
// (The Vulkan renderer runs these hooks too; the anti-aliasing pass, smaa.cpp, is Direct3D 12 only.)
#include <cstdint>
#include <memory>

#include "bloom.h"
#include "smaa.h"
#include "core/log.h"
#include "gpu/backend_common.h"
#include "gpu/ext.h"
#include "gpu/texture.h"

namespace bloom {
uint32_t g_level = 2;
bool g_soft_focus = false;
uint32_t g_hud_opacity = 100;

namespace {

uint32_t Addr(uint32_t a) { return a & 0x0FFFFFFF; }  // targets are named by physical address, textures by virtual

// D3DFVF: position XYZRHW with four sets of texture coordinates
bool FourTapQuad(const gpu::State& s) {
    return !(s.vs_handle & 1) && (s.vs_handle & 0xE) == 0x4 && (s.vs_handle & 0xF00) == 0x400;
}

bool SizeOf(uint32_t texture, uint32_t w, uint32_t h) {
    gpu::TextureDesc d{};
    return texture && gpu::Describe(texture, d) && d.width == w && d.height == h;
}

// the soft focus over the scene: a small blurred picture of it, blended by alpha
bool SoftFocus(const gpu::State& s) {
    if (s.zs.header || !FourTapQuad(s) || !s.textures[0]) return false;
    if (!s.simple[0x304 / 4] || s.simple[0x344 / 4] != 0x302 || s.simple[0x348 / 4] != 0x303) return false;
    uint32_t w = 0, h = 0;
    gpu::SurfaceSize(s.rt, w, h);
    if (w != 640 || h != 480) return false;
    gpu::TextureDesc d{};
    if (!gpu::Describe(s.textures[0], d) || !d.linear) return false;
    return (d.width == 320 && d.height == 240) || (d.width == 160 && d.height == 120) || (d.width == 80 && d.height == 60);
}

// A piece of the HUD: once the frame is finished, vertex program draws without a depth test that blend a paletted
// picture over it. The menus are plain screen space quads (FVF), and what covers the screen (the shade behind the
// pause menu) has no palette. The font's 512x256 picture is left out: hints and subtitles are for reading.
bool Hud(const gpu::State& s) {
    if (s.rs[gpu::kRsZEnable] || !(s.vs_handle & 1) || s.ps || !s.textures[0] || !s.simple[0x304 / 4]) return false;
    uint32_t w = 0, h = 0;
    gpu::SurfaceSize(s.rt, w, h);
    if (w != 640 || h != 480) return false;
    gpu::TextureDesc d{};
    return gpu::Describe(s.textures[0], d) && d.format == 0x0B && d.width < 512;
}

enum class Kind { Other, Chain, Add };

class Bloom : public gpu::Extension {
public:
    bool Settings() override {
        finished_ = false;
        // off and original share a size
        const uint32_t size = g_level == 3 ? 4 : g_level == 2 ? 2 : 1;
        const bool changed = size_ && size != size_;
        size_ = size;
        return changed;
    }
    bool SkipDraw(const gpu::State& s) override {
        const uint32_t opacity = g_hud_opacity;  // the panel can change it meanwhile
        gpu::g_draw_fade = 1;
        if (FourTapQuad(s)) finished_ = true;
        if (opacity < 100 && finished_ && Hud(s)) {
            LOG_FIRST(1, "hud: found its draws, opacity %u%%", opacity);
            kind_ = Kind::Other;
            gpu::g_draw_fade = float(opacity) / 100;
            return !opacity;
        }
        if (SoftFocus(s)) {
            LOG_FIRST(1, "soft focus: found the draw that lays it over the scene");
            kind_ = Kind::Other;
            return !g_soft_focus;
        }
        kind_ = Classify(s);
        if (kind_ == Kind::Other || g_level) return false;
        kind_ = Kind::Other;  // no EndDraw follows
        return true;
    }
    bool TargetKey(const gpu::Surface& s, bool depth, uint64_t& key) override {
        made_copy_ = false;
        if (!depth && kind_ == Kind::Chain && Addr(s.data) == atlas_) {
            key |= gpu::kKeyExtCopy;
            made_copy_ = true;
        }
        return true;
    }
    void MakeTarget(const gpu::Surface&, bool depth, uint32_t gw, uint32_t gh, float& scale, DXGI_FORMAT&) override {
        if (depth || !made_copy_) return;
        scale = float(size_ ? size_ : 1);
        LOG_FIRST(4, "bloom: its %ux%u target made %.0fx the console's size", gw, gh, scale);
    }
    void Sample(uint32_t data, bool depth, int, uint64_t& key, float&, bool&) override {
        if (depth || kind_ == Kind::Other || !atlas_) return;
        const uint32_t a = Addr(data);
        if (a >= atlas_ && a < atlas_ + kAtlasBytes) key |= gpu::kKeyExtCopy;
    }
    void EndDraw() override { kind_ = Kind::Other; }
    ID3D12Resource* Frame(gpu::Context& c, ID3D12Resource* src, DXGI_FORMAT& fmt) override {
        return smaa::Frame(c, src, fmt);
    }

private:
    static constexpr uint32_t kAtlasBytes = 640 * 480 * 4;

    Kind Classify(const gpu::State& s) {
        uint32_t w = 0, h = 0;
        gpu::SurfaceSize(s.rt, w, h);
        if (w != 640 || h != 480 || !FourTapQuad(s)) return Kind::Other;
        if (!s.zs.header && s.textures[0]) {
            // the add over the scene reads the four blurred sizes
            if (atlas_ && Addr(s.rt.data) != atlas_ && SizeOf(s.textures[0], 80, 60) && SizeOf(s.textures[1], 40, 30) &&
                SizeOf(s.textures[2], 20, 15) && SizeOf(s.textures[3], 10, 7)) {
                LOG_FIRST(1, "bloom: found the draw that adds it to the scene");
                return Kind::Add;
            }
            // a halving or a blur: the scene or a rectangle of the atlas, into the atlas
            gpu::TextureDesc d{};
            if (!gpu::Describe(s.textures[0], d)) return Kind::Other;
            const uint32_t rt = Addr(s.rt.data), t = Addr(d.data);
            // Only a surface that reads rectangles of itself is the atlas. A full screen pass that reads another
            // 640x480 surface into the scene (some scenes blur a copy of the frame back over it, and that copy is
            // kept in the atlas's surface) used to make the scene's surface the atlas for the rest of the frame:
            // that pass went into a copy nobody shows, and the add then read the frame copy instead of the blurred
            // pictures, which is a blinding white screen.
            const bool from_atlas = t >= rt && t < rt + kAtlasBytes && d.width <= 320;
            if (from_atlas && atlas_ != rt) {
                LOG_FIRST(8, "bloom: its pictures are kept in the surface at %08X", rt);
                atlas_ = rt;
            }
            // the first halving: the scene, into a 320x240 viewport of the atlas. Into the whole surface it is the
            // frame copied there for another effect: rewinding time smears that copy back over the scene in rings.
            // Taken for the halving it went into the bloom's copy, the rings read what the surface held before,
            // and the screen turned white.
            const bool from_scene = d.width == 640 && d.height == 480 && t != rt && rt == atlas_ && s.viewport.w < 640;
            if (from_scene || from_atlas) return Kind::Chain;
        }
        return Kind::Other;
    }

    Kind kind_ = Kind::Other;
    uint32_t atlas_ = 0;  // where the atlas's pixels are in the console's memory
    uint32_t size_ = 0;
    bool made_copy_ = false;
    bool finished_ = false;  // this frame's post processing has begun: the HUD follows it
};

}  // namespace

void Init() { gpu::SetExtension(std::make_unique<Bloom>()); }

}  // namespace bloom
