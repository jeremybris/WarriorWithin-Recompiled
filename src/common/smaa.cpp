// The anti-aliasing option (anti_aliasing in the settings file: 0 off, 1 SMAA).
//
// SMAA (Jimenez et al. 2012, the reference SMAA.hlsl, "high" preset, luma edges) over the finished frame, at the
// frame's own size and before it is scaled to the screen: three full screen passes, the edges, their blending weights
// (from the area and search tables), then the frame blended along them. Its source and tables: third_party/smaa.
// (Direct3D 12 only: it is run from the gpu::Extension in bloom.cpp.)
#include <cstring>
#include <string>

#include "smaa.h"
#ifndef _WIN32
#include <dxguids/dxguids.h>  // the interface ids IID_PPV_ARGS asks for
#endif
#include "core/log.h"

#include "../../third_party/smaa/AreaTex.h"
#include "../../third_party/smaa/SearchTex.h"
#include "../../third_party/smaa/smaa_core.inc"

namespace smaa {
uint32_t g_mode = 0;

namespace {

using Microsoft::WRL::ComPtr;

constexpr DXGI_FORMAT kBgra = DXGI_FORMAT_B8G8R8A8_UNORM;

// the reference shader with its three passes; t0..t2 their inputs, b1 the target's metrics, s0 linear, s1 point
const std::string& Source() {
    static const std::string s = [] {
        std::string h = R"(
#define SMAA_CUSTOM_SL 1
#define SMAA_PRESET_HIGH 1
SamplerState LinearSampler : register(s0);
SamplerState PointSampler : register(s1);
cbuffer B : register(b1) { float4 rtm; float4 pad; };
#define SMAA_RT_METRICS rtm
#define SMAATexture2D(tex) Texture2D tex
#define SMAATexturePass2D(tex) tex
#define SMAASampleLevelZero(tex, coord) tex.SampleLevel(LinearSampler, coord, 0)
#define SMAASampleLevelZeroPoint(tex, coord) tex.SampleLevel(PointSampler, coord, 0)
#define SMAASampleLevelZeroOffset(tex, coord, offset) tex.SampleLevel(LinearSampler, coord, 0, offset)
#define SMAASample(tex, coord) tex.Sample(LinearSampler, coord)
#define SMAASamplePoint(tex, coord) tex.Sample(PointSampler, coord)
#define SMAASampleOffset(tex, coord, offset) tex.Sample(LinearSampler, coord, offset)
#define SMAA_FLATTEN [flatten]
#define SMAA_BRANCH [branch]
#define SMAAGather(tex, coord) tex.Gather(LinearSampler, coord, 0)
)";
        for (const char* c : kSmaaCore) h += c;
        h += R"(
Texture2D t0 : register(t0);
Texture2D t1 : register(t1);
Texture2D t2 : register(t2);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float4 edges(O i) : SV_Target {
    float4 off[3];
    SMAAEdgeDetectionVS(i.uv, off);
    return float4(SMAALumaEdgeDetectionPS(i.uv, off, t0), 0, 0);
}
float4 weights(O i) : SV_Target {
    float2 pix;
    float4 off[3];
    SMAABlendingWeightCalculationVS(i.uv, pix, off);
    return SMAABlendingWeightCalculationPS(i.uv, pix, off, t0, t1, t2, float4(0, 0, 0, 0));
}
float4 blend(O i) : SV_Target {
    float4 off;
    SMAANeighborhoodBlendingVS(i.uv, off);
    return SMAANeighborhoodBlendingPS(i.uv, off, t0, t1);
}
)";
        return h;
    }();
    return s;
}

D3D12_RESOURCE_DESC Desc(DXGI_FORMAT f, uint64_t w, uint32_t h) {
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = w;
    d.Height = h;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.Format = f;
    d.SampleDesc.Count = 1;
    return d;
}

struct Image {
    ComPtr<ID3D12Resource> res;
    D3D12_RESOURCE_STATES state{};
};

ComPtr<ID3D12DescriptorHeap> g_views;  // the three targets' views
ComPtr<ID3D12Resource> g_area, g_search;
Image g_edges, g_weights, g_out;
bool g_failed = false;

// a table, uploaded once
bool Table(gpu::Context& c, ComPtr<ID3D12Resource>& res, DXGI_FORMAT f, uint32_t w, uint32_t h, uint32_t pitch,
           const unsigned char* bytes) {
    ID3D12Device* dev = c.Device();
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td = Desc(f, w, h);
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                            IID_PPV_ARGS(&res)))) {
        return false;
    }
    const uint32_t row = (pitch + 255) & ~255u;
    D3D12_HEAP_PROPERTIES up{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = uint64_t(row) * h;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> buf;
    uint8_t* map = nullptr;
    if (FAILED(dev->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                            IID_PPV_ARGS(&buf))) ||
        FAILED(buf->Map(0, nullptr, reinterpret_cast<void**>(&map)))) {
        return false;
    }
    for (uint32_t y = 0; y < h; y++) std::memcpy(map + size_t(y) * row, bytes + size_t(y) * pitch, pitch);
    buf->Unmap(0, nullptr);
    D3D12_TEXTURE_COPY_LOCATION dl{res.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_TEXTURE_COPY_LOCATION sl{buf.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    sl.PlacedFootprint.Footprint = {f, w, h, 1, row};
    c.List()->CopyTextureRegion(&dl, 0, 0, 0, &sl, nullptr);
    D3D12_RESOURCE_STATES st = D3D12_RESOURCE_STATE_COPY_DEST;
    c.Transition(res.Get(), st, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    c.Release(buf);  // the copy reads it
    return true;
}

bool Tables(gpu::Context& c) {
    if (g_area && g_search && g_views) return true;
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 3};
    if (FAILED(c.Device()->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_views))) ||
        !Table(c, g_area, DXGI_FORMAT_R8G8_UNORM, AREATEX_WIDTH, AREATEX_HEIGHT, AREATEX_PITCH, areaTexBytes) ||
        !Table(c, g_search, DXGI_FORMAT_R8_UNORM, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, SEARCHTEX_PITCH, searchTexBytes)) {
        g_failed = true;
        g_area.Reset();
        g_search.Reset();
        g_views.Reset();
        LOGR("anti-aliasing: SMAA's tables could not be made; it stays off");
        return false;
    }
    LOGR("anti-aliasing: SMAA on");
    return true;
}

bool Ensure(gpu::Context& c, Image& im, DXGI_FORMAT f, uint32_t w, uint32_t h) {
    if (im.res && (im.res->GetDesc().Width != w || im.res->GetDesc().Height != h)) {
        c.Release(im.res);  // the size changed; the GPU may still read the old one
        im.res.Reset();
    }
    if (im.res) return true;
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td = Desc(f, w, h);
    td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE cv{};
    cv.Format = f;
    im.state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    return SUCCEEDED(c.Device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, im.state, &cv, IID_PPV_ARGS(&im.res)));
}

}  // namespace

ID3D12Resource* Frame(gpu::Context& c, ID3D12Resource* src, DXGI_FORMAT& fmt) {
    if (!g_mode || g_failed || !Tables(c)) return nullptr;
    const D3D12_RESOURCE_DESC sd = src->GetDesc();
    const uint32_t w = uint32_t(sd.Width), h = sd.Height;
    if (!Ensure(c, g_edges, DXGI_FORMAT_R8G8_UNORM, w, h) || !Ensure(c, g_weights, DXGI_FORMAT_R8G8B8A8_UNORM, w, h) ||
        !Ensure(c, g_out, kBgra, w, h)) {
        LOG_FIRST(1, "anti-aliasing: SMAA's targets could not be made at %ux%u", w, h);
        return nullptr;
    }
    ID3D12Device* dev = c.Device();
    ID3D12GraphicsCommandList* cl = c.List();
    const uint32_t inc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    D3D12_CPU_DESCRIPTOR_HANDLE rh = g_views->GetCPUDescriptorHandleForHeapStart();
    const char* hlsl = Source().c_str();
    const float zero[4] = {0, 0, 0, 0};
    const float p[8] = {1.0f / float(w), 1.0f / float(h), float(w), float(h)};
    // 1: edges (the pass discards edge-free pixels, so cleared first)
    c.Transition(g_edges.res.Get(), g_edges.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    dev->CreateRenderTargetView(g_edges.res.Get(), nullptr, rh);
    cl->ClearRenderTargetView(rh, zero, 0, nullptr);
    {
        ID3D12Resource* in[3] = {src, nullptr, nullptr};
        DXGI_FORMAT f[3] = {fmt, kBgra, kBgra};
        c.Pass(hlsl, "edges", DXGI_FORMAT_R8G8_UNORM, rh, w, h, in, f, p, -1);
    }
    c.Transition(g_edges.res.Get(), g_edges.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    // 2: blending weights
    rh.ptr += inc;
    c.Transition(g_weights.res.Get(), g_weights.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    dev->CreateRenderTargetView(g_weights.res.Get(), nullptr, rh);
    cl->ClearRenderTargetView(rh, zero, 0, nullptr);
    {
        ID3D12Resource* in[3] = {g_edges.res.Get(), g_area.Get(), g_search.Get()};
        DXGI_FORMAT f[3] = {DXGI_FORMAT_R8G8_UNORM, DXGI_FORMAT_R8G8_UNORM, DXGI_FORMAT_R8_UNORM};
        c.Pass(hlsl, "weights", DXGI_FORMAT_R8G8B8A8_UNORM, rh, w, h, in, f, p, -1);
    }
    c.Transition(g_weights.res.Get(), g_weights.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    // 3: the frame blended along the edges
    rh.ptr += inc;
    c.Transition(g_out.res.Get(), g_out.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    dev->CreateRenderTargetView(g_out.res.Get(), nullptr, rh);
    {
        ID3D12Resource* in[3] = {src, g_weights.res.Get(), nullptr};
        DXGI_FORMAT f[3] = {fmt, DXGI_FORMAT_R8G8B8A8_UNORM, kBgra};
        c.Pass(hlsl, "blend", kBgra, rh, w, h, in, f, p, -1);
    }
    c.Transition(g_out.res.Get(), g_out.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    fmt = kBgra;
    return g_out.res.Get();
}

}  // namespace smaa
