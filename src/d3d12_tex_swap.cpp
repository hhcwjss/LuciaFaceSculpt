#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

#include "MinHook.h"
#include "d3d12_tex_swap.h"

namespace d3d12_tex_swap {
namespace {

using LogFn = void (*)(const char*, ...);
using CallbackFn = void (*)();

LogFn      g_log = nullptr;
CallbackFn g_on_swapped = nullptr;

// Explicit MSVC-ABI vtable helpers (avoids MinGW vs MSVC struct-return sret mismatch!)
using FnResGetDesc       = D3D12_RESOURCE_DESC* (STDMETHODCALLTYPE*)(ID3D12Resource* self, D3D12_RESOURCE_DESC* out);
using FnResMap           = HRESULT (STDMETHODCALLTYPE*)(ID3D12Resource* self, UINT sub, const D3D12_RANGE* readRange, void** ppData);
using FnCmdCopyBufRegion = void    (STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList* self, ID3D12Resource* pDstBuffer, UINT64 DstOffset, ID3D12Resource* pSrcBuffer, UINT64 SrcOffset, UINT64 NumBytes);
using FnCmdCopyTexRegion = void    (STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList* self, const D3D12_TEXTURE_COPY_LOCATION* pDst, UINT DstX, UINT DstY, UINT DstZ, const D3D12_TEXTURE_COPY_LOCATION* pSrc, const D3D12_BOX* pSrcBox);
using FnQueueExec        = void    (STDMETHODCALLTYPE*)(ID3D12CommandQueue* self, UINT NumLists, ID3D12CommandList* const* ppLists);
using FnQueueGetDesc     = D3D12_COMMAND_QUEUE_DESC* (STDMETHODCALLTYPE*)(ID3D12CommandQueue* self, D3D12_COMMAND_QUEUE_DESC* out);

inline void** vtbl_of(void* obj) { return *reinterpret_cast<void***>(obj); }

inline D3D12_RESOURCE_DESC get_res_desc(ID3D12Resource* res)
{
    D3D12_RESOURCE_DESC d{};
    if (res) reinterpret_cast<FnResGetDesc>(vtbl_of(res)[10])(res, &d);
    return d;
}

inline D3D12_COMMAND_QUEUE_DESC get_queue_desc(ID3D12CommandQueue* q)
{
    D3D12_COMMAND_QUEUE_DESC d{};
    if (q) reinterpret_cast<FnQueueGetDesc>(vtbl_of(q)[18])(q, &d);
    return d;
}

inline HRESULT map_res(ID3D12Resource* res, UINT sub, const D3D12_RANGE* r, void** pp)
{
    return reinterpret_cast<FnResMap>(vtbl_of(res)[8])(res, sub, r, pp);
}

inline void copy_buf_region(ID3D12GraphicsCommandList* cl, ID3D12Resource* dst, UINT64 dstOff,
                            ID3D12Resource* src, UINT64 srcOff, UINT64 bytes)
{
    reinterpret_cast<FnCmdCopyBufRegion>(vtbl_of(cl)[15])(cl, dst, dstOff, src, srcOff, bytes);
}

// Universal Lucia head skin BC1 (albedo) and BC5 (normal) teeth signatures at block row by=220
constexpr uint32_t kTeethBy        = 220;
constexpr uint32_t kAlbRowByteOff  = 180 * 8;  // 1440
constexpr uint64_t kAlbSig0        = 0xFFFFAA00914599C6ull;
constexpr uint64_t kAlbSig1        = 0xFEAE2A00890499C6ull;

constexpr uint32_t kNrmRowByteOff  = 184 * 16; // 2944
constexpr uint64_t kNrmSig0        = 0xCC0D58FAB3F48284ull;
constexpr uint64_t kNrmSig1        = 0x5310AF49E8DC797Aull;

// Mip-1 (512x512, mips=8) teeth signatures auto-extracted from vanilla_lucia.skin at startup
constexpr uint32_t kTeethBy512     = 110;
constexpr uint32_t kAlbRowByte512  = 90 * 8;   // 720
constexpr uint32_t kNrmRowByte512  = 92 * 16;  // 1472
uint64_t g_alb512_sig0 = 0, g_alb512_sig1 = 0;
uint64_t g_nrm512_sig0 = 0, g_nrm512_sig1 = 0;
std::atomic<bool> g_has_512_sigs{false};

// Lucia real 3D eyeball 512x512 BC7_UNORM_SRGB (mips=8) signatures at block (by=64, bx=52)
constexpr uint32_t kEyeBy          = 64;
constexpr uint32_t kEyeRowByteOff  = 52 * 16; // 832
constexpr uint64_t kEye0Sig0       = 0x73E83031C26A5040ull; // 794f6d1c8c269f94
constexpr uint64_t kEye0Sig1       = 0x78AB568923550139ull;
constexpr uint64_t kEye1Sig0       = 0x74E884AAE42D9640ull; // 429453b7a2eb9980 (live clean sclera!)
constexpr uint64_t kEye1Sig1       = 0x36BD679855335538ull;

constexpr size_t kAlbTotalBytes = 699048;  // 1024x1024 BC1 mips 0..8
constexpr size_t kNrmTotalBytes = 1398096; // 1024x1024 BC5 mips 0..8
constexpr size_t kEyeTotalBytes = 349520;  // 512x512 BC7 mips 0..7
constexpr UINT   kSkinMipCount  = 9;
constexpr UINT   kEyeMipCount   = 8;

FnCmdCopyTexRegion g_orig_copy_tex = nullptr;
FnQueueExec        g_orig_exec = nullptr;

std::mutex g_mtx;
ID3D12Device*       g_dev = nullptr;
ID3D12Resource*     g_albedo_res = nullptr;
ID3D12Resource*     g_normal_res = nullptr;
D3D12_RESOURCE_DESC g_albedo_desc{};
D3D12_RESOURCE_DESC g_normal_desc{};
DXGI_FORMAT         g_albedo_copy_fmt = DXGI_FORMAT_BC1_UNORM_SRGB;
DXGI_FORMAT         g_normal_copy_fmt = DXGI_FORMAT_BC5_UNORM;
UINT                g_albedo_slice_base = 0;
UINT                g_normal_slice_base = 0;

ID3D12Resource*     g_albedo512_res = nullptr;
ID3D12Resource*     g_normal512_res = nullptr;
D3D12_RESOURCE_DESC g_albedo512_desc{};
D3D12_RESOURCE_DESC g_normal512_desc{};
DXGI_FORMAT         g_albedo512_copy_fmt = DXGI_FORMAT_BC1_UNORM_SRGB;
DXGI_FORMAT         g_normal512_copy_fmt = DXGI_FORMAT_BC5_UNORM;
UINT                g_albedo512_slice_base = 0;
UINT                g_normal512_slice_base = 0;

struct EyeTarget {
    ID3D12Resource*     res = nullptr;
    D3D12_RESOURCE_DESC desc{};
    DXGI_FORMAT         copy_fmt = DXGI_FORMAT_BC7_UNORM_SRGB;
    UINT                slice_base = 0;
};
EyeTarget g_eyes[2]{};

std::vector<uint8_t> g_vanilla_alb;
std::vector<uint8_t> g_vanilla_nrm;
std::vector<uint8_t> g_want_alb;
std::vector<uint8_t> g_want_nrm;
bool g_has_custom_want = false;

// LFE2 live eye pack (clean sclera vanilla DDS + 256x256 center templates for Ellie, Ice, Silver, and 360-deg Hue)
bool g_eye_pack_loaded = false;
std::vector<uint8_t> g_eye_base_dds;    // 349,520 B (100% bit-exact 429453b7a2eb9980.dds)
std::vector<uint8_t> g_eye_tpl;         // 256*256*4 (R=fiber_lum, G=iris_w, B=pup_w, A=base_alpha)
std::vector<uint8_t> g_eye_base_rgb;    // 256*256*3 (clean sclera RGB)
std::vector<uint8_t> g_eye_ellie_rgba;  // 256*256*4 (official 2K TLOU2 Ellie eye)
std::vector<uint8_t> g_eye_ice_rgba;    // 256*256*4 (official Rockstar Ice Blue on clean sclera)
std::vector<uint8_t> g_eye_silv_rgba;   // 256*256*4 (official Rockstar Silver Grey on clean sclera)
std::vector<uint8_t> g_eye_synth_dds;   // synthesized 349,520 B BC7 ready to upload

int   g_eye_hue_val = 0;       // 0=Vanilla, 1=Ellie, 2=IceBlue, 3=SilverGrey, 5..360=custom hue deg
float g_eye_light_delta = 0.f; // -0.50 .. +0.50
bool  g_eye_synth_dirty = true;

std::atomic<bool> g_swap_pending{false};
std::atomic<bool> g_eye_swap_pending{false};
std::atomic<bool> g_alb_captured{false};
std::atomic<bool> g_nrm_captured{false};
std::atomic<bool> g_eye0_captured{false};
std::atomic<bool> g_eye1_captured{false};
std::atomic<uint32_t> g_pending_probes_cnt{0};

// Tiny 64 KB READBACK ring buffer for zero-stall 16-byte GPU signature inspection
constexpr uint32_t kRbSlots = 4096;
constexpr size_t   kRbBytes = size_t(kRbSlots) * 16;
ID3D12Resource*    g_rb_buf = nullptr;
uint8_t*           g_rb_mapped = nullptr;
uint32_t           g_rb_cursor = 0;

enum ProbeKind : uint8_t {
    PROBE_SKIN_BC1     = 0,
    PROBE_SKIN_BC5     = 1,
    PROBE_EYE_BC7      = 2,
    PROBE_SKIN512_BC1  = 3,
    PROBE_SKIN512_BC5  = 4,
};

struct PendingProbe {
    ID3D12Resource* dst_res;
    D3D12_RESOURCE_DESC dd;
    DXGI_FORMAT copy_fmt;
    UINT slice_base;
    uint32_t slot;
    ProbeKind kind;
    uint64_t submit_ms;
};
std::vector<PendingProbe> g_probes;
std::atomic<uint32_t> g_total_probes{0};

// ---- Safe COM lifetime for captured game textures ----------------------------------------------
// We hold our own reference on every captured texture so it can NEVER be freed under us
// (use-after-free crash fix). Before each upload we check whether the game still uses it;
// if we are the only owner left, the game streamed it out -> drop it and re-capture the new one.
void hold_res(ID3D12Resource*& slot, ID3D12Resource* r)
{
    if (slot == r) return;
    if (r) r->AddRef();
    if (slot) slot->Release();
    slot = r;
}

bool game_still_owns(ID3D12Resource*& slot)
{
    if (!slot) return false;
    slot->AddRef();
    const ULONG n = slot->Release();
    if (n <= 1) {
        slot->Release();
        slot = nullptr;
        return false;
    }
    return true;
}

// Private upload pipeline (created lazily on first live swap)
ID3D12CommandAllocator*    g_up_alloc = nullptr;
ID3D12GraphicsCommandList* g_up_list  = nullptr;
ID3D12Resource*            g_up_buf   = nullptr;
ID3D12Fence*               g_up_fence = nullptr;
HANDLE                     g_up_event = nullptr;
uint64_t                   g_up_fence_val = 0;
uint8_t*                   g_up_mapped = nullptr;
constexpr size_t           kUpBufSize  = 4u * 1024u * 1024u; // 4 MB

inline bool is_bc1_fmt(DXGI_FORMAT f)
{
    return f == DXGI_FORMAT_BC1_TYPELESS || f == DXGI_FORMAT_BC1_UNORM || f == DXGI_FORMAT_BC1_UNORM_SRGB;
}

inline bool is_bc5_fmt(DXGI_FORMAT f)
{
    return f == DXGI_FORMAT_BC5_TYPELESS || f == DXGI_FORMAT_BC5_UNORM || f == DXGI_FORMAT_BC5_SNORM;
}

inline bool is_bc7_fmt(DXGI_FORMAT f)
{
    return f == DXGI_FORMAT_BC7_TYPELESS || f == DXGI_FORMAT_BC7_UNORM || f == DXGI_FORMAT_BC7_UNORM_SRGB;
}

void mip_info(UINT base_dim, UINT m, UINT bsz, UINT& w, UINT& h, UINT& rows, UINT& src_pitch, size_t& dds_off)
{
    dds_off = 0;
    for (UINT i = 0; i < m; ++i) {
        UINT mw = std::max(1u, base_dim >> i);
        UINT mh = std::max(1u, base_dim >> i);
        UINT bx = std::max(1u, (mw + 3u) / 4u);
        UINT by = std::max(1u, (mh + 3u) / 4u);
        dds_off += size_t(bx) * size_t(by) * bsz;
    }
    w = std::max(1u, base_dim >> m);
    h = std::max(1u, base_dim >> m);
    UINT bx = std::max(1u, (w + 3u) / 4u);
    rows = std::max(1u, (h + 3u) / 4u);
    src_pitch = bx * bsz;
}

// ---- Hardware-Spec BC7 Mode 6 Block Encoder (50+ dB PSNR, <0.8 ms for full iris mip chain!) ----

inline void encode_bc7_mode6_block(const uint8_t px[16][4], uint8_t out[16])
{
    float cmin[4] = {255.f, 255.f, 255.f, 255.f};
    float cmax[4] = {0.f, 0.f, 0.f, 0.f};
    for (int i = 0; i < 16; ++i) {
        for (int c = 0; c < 4; ++c) {
            const float v = static_cast<float>(px[i][c]);
            if (v < cmin[c]) cmin[c] = v;
            if (v > cmax[c]) cmax[c] = v;
        }
    }
    float axis[4], mid[4];
    for (int c = 0; c < 4; ++c) {
        axis[c] = cmax[c] - cmin[c];
        mid[c]  = 0.5f * (cmin[c] + cmax[c]);
    }
    int i0 = 0, i1 = 0;
    float pmin = 1e30f, pmax = -1e30f;
    for (int i = 0; i < 16; ++i) {
        float d = 0.f;
        for (int c = 0; c < 4; ++c) d += (static_cast<float>(px[i][c]) - mid[c]) * axis[c];
        if (d < pmin) { pmin = d; i0 = i; }
        if (d > pmax) { pmax = d; i1 = i; }
    }
    uint8_t p0 = (((px[i0][0] & 1) + (px[i0][1] & 1) + (px[i0][2] & 1)) >= 2) ? 1u : 0u;
    uint8_t p1 = (((px[i1][0] & 1) + (px[i1][1] & 1) + (px[i1][2] & 1)) >= 2) ? 1u : 0u;
    uint8_t v0[4], v1[4];
    float q0[4], q1[4], diff[4];
    float denom = 0.f;
    for (int c = 0; c < 4; ++c) {
        v0[c] = px[i0][c] >> 1;
        v1[c] = px[i1][c] >> 1;
        q0[c] = static_cast<float>((v0[c] << 1) | p0);
        q1[c] = static_cast<float>((v1[c] << 1) | p1);
        diff[c] = q1[c] - q0[c];
        denom += diff[c] * diff[c];
    }
    uint8_t idx[16];
    const float inv_denom = (denom > 1e-4f) ? (1.f / denom) : 0.f;
    for (int i = 0; i < 16; ++i) {
        if (inv_denom > 0.f) {
            float dot = 0.f;
            for (int c = 0; c < 4; ++c) dot += (static_cast<float>(px[i][c]) - q0[c]) * diff[c];
            const float t = std::clamp(dot * inv_denom, 0.f, 1.f);
            idx[i] = static_cast<uint8_t>(std::lround(t * 15.f));
        } else {
            idx[i] = 0;
        }
    }
    if (idx[0] >= 8) {
        for (int c = 0; c < 4; ++c) std::swap(v0[c], v1[c]);
        std::swap(p0, p1);
        for (int i = 0; i < 16; ++i) idx[i] = static_cast<uint8_t>(15u - idx[i]);
    }
    uint64_t lo = 64ull; // BC7 Mode 6: bit 6 set (0x40)
    lo |= (uint64_t(v0[0]) << 7)  | (uint64_t(v1[0]) << 14);
    lo |= (uint64_t(v0[1]) << 21) | (uint64_t(v1[1]) << 28);
    lo |= (uint64_t(v0[2]) << 35) | (uint64_t(v1[2]) << 42);
    lo |= (uint64_t(v0[3]) << 49) | (uint64_t(v1[3]) << 56);
    lo |= (uint64_t(p0) << 63);

    uint64_t hi = uint64_t(p1);
    hi |= (uint64_t(idx[0] & 7u) << 1);
    for (int i = 1; i < 16; ++i) hi |= (uint64_t(idx[i] & 15u) << (4 + (i - 1) * 4));

    std::memcpy(out, &lo, 8);
    std::memcpy(out + 8, &hi, 8);
}

inline void eye_hue_to_rgb(float deg, float out[3])
{
    float h = std::fmod(deg, 360.f);
    if (h < 0.f) h += 360.f;
    const float c = 0.86f;
    const float x = c * (1.f - std::fabs(std::fmod(h / 60.f, 2.f) - 1.f));
    const float m = 0.14f;
    float r = 0, g = 0, b = 0;
    if      (h < 60.f)  { r = c; g = x; b = 0; }
    else if (h < 120.f) { r = x; g = c; b = 0; }
    else if (h < 180.f) { r = 0; g = c; b = x; }
    else if (h < 240.f) { r = 0; g = x; b = c; }
    else if (h < 300.f) { r = x; g = 0; b = c; }
    else                { r = c; g = 0; b = x; }
    out[0] = r + m;
    out[1] = g + m;
    out[2] = b + m;
}

// Synthesizes a 512x512 BC7 (all 8 mips, 349,520 B) eyeball texture:
// - Starts with 100% BIT-EXACT clean vanilla sclera (429453b7a2eb9980.dds)
// - Only encodes 4x4 blocks inside the center 256x256 iris where base_alpha > 0!
//   => ZERO spiderwebs, ZERO dark veins, ZERO sclera color bleed on ANY preset or custom hue!
void synthesize_eye_dds_locked()
{
    if (!g_eye_pack_loaded || g_eye_base_dds.size() != kEyeTotalBytes) return;
    g_eye_synth_dds = g_eye_base_dds; // 100% bit-exact clean sclera on all 8 mips!
    if (g_eye_hue_val <= 0) {
        g_eye_synth_dirty = false;
        return;
    }

    // Build 256x256 center RGBA (corresponding to x=[128..384), y=[128..384) of the 512x512 eye)
    std::vector<uint8_t> cur(256u * 256u * 4u);
    const float light_mul = std::clamp(1.0f + g_eye_light_delta * 1.10f, 0.42f, 1.75f);
    const float light_gam = std::clamp(1.0f - g_eye_light_delta * 0.55f, 0.65f, 1.45f);

    if (g_eye_hue_val == 1 || g_eye_hue_val == 2 || g_eye_hue_val == 3) {
        const std::vector<uint8_t>& src =
            (g_eye_hue_val == 1) ? g_eye_ellie_rgba :
            (g_eye_hue_val == 2) ? g_eye_ice_rgba : g_eye_silv_rgba;
        for (size_t i = 0; i < 256u * 256u; ++i) {
            const uint8_t a = g_eye_tpl[i * 4 + 3];
            if (a == 0) {
                cur[i * 4 + 0] = g_eye_base_rgb[i * 3 + 0];
                cur[i * 4 + 1] = g_eye_base_rgb[i * 3 + 1];
                cur[i * 4 + 2] = g_eye_base_rgb[i * 3 + 2];
                cur[i * 4 + 3] = 0;
            } else if (std::fabs(g_eye_light_delta) < 0.005f) {
                cur[i * 4 + 0] = src[i * 4 + 0];
                cur[i * 4 + 1] = src[i * 4 + 1];
                cur[i * 4 + 2] = src[i * 4 + 2];
                cur[i * 4 + 3] = a;
            } else {
                const float w = static_cast<float>(a) / 255.f;
                const float br = static_cast<float>(g_eye_base_rgb[i * 3 + 0]) / 255.f;
                const float bg = static_cast<float>(g_eye_base_rgb[i * 3 + 1]) / 255.f;
                const float bb = static_cast<float>(g_eye_base_rgb[i * 3 + 2]) / 255.f;
                const float sr = std::pow(static_cast<float>(src[i * 4 + 0]) / 255.f, light_gam);
                const float sg = std::pow(static_cast<float>(src[i * 4 + 1]) / 255.f, light_gam);
                const float sb = std::pow(static_cast<float>(src[i * 4 + 2]) / 255.f, light_gam);
                cur[i * 4 + 0] = static_cast<uint8_t>(std::lround(std::clamp(br * (1.f - w) + sr * w, 0.f, 1.f) * 255.f));
                cur[i * 4 + 1] = static_cast<uint8_t>(std::lround(std::clamp(bg * (1.f - w) + sg * w, 0.f, 1.f) * 255.f));
                cur[i * 4 + 2] = static_cast<uint8_t>(std::lround(std::clamp(bb * (1.f - w) + sb * w, 0.f, 1.f) * 255.f));
                cur[i * 4 + 3] = a;
            }
        }
    } else {
        // Full 360-degree live custom iris color on 429453b7a2eb9980's exact alpha mask!
        float trgb[3]{};
        eye_hue_to_rgb(static_cast<float>(g_eye_hue_val), trgb);
        for (int y = 0; y < 256; ++y) {
            const float dy = static_cast<float>(y) - 127.5f;
            for (int x = 0; x < 256; ++x) {
                const size_t i = size_t(y) * 256u + size_t(x);
                const uint8_t a_u8 = g_eye_tpl[i * 4 + 3];
                if (a_u8 == 0) {
                    cur[i * 4 + 0] = g_eye_base_rgb[i * 3 + 0];
                    cur[i * 4 + 1] = g_eye_base_rgb[i * 3 + 1];
                    cur[i * 4 + 2] = g_eye_base_rgb[i * 3 + 2];
                    cur[i * 4 + 3] = 0;
                    continue;
                }
                const float dx = static_cast<float>(x) - 127.5f;
                const float dist = std::sqrt(dx * dx + dy * dy);
                const float r_norm = std::clamp((dist - 34.f) / (92.f - 34.f), 0.f, 1.f);
                const float limbal = 1.f - 0.48f * std::pow(std::clamp((r_norm - 0.76f) / 0.24f, 0.f, 1.f), 1.5f);

                const float lum = static_cast<float>(g_eye_tpl[i * 4 + 0]) / 255.f;
                const float iw  = static_cast<float>(g_eye_tpl[i * 4 + 1]) / 255.f;
                const float pw  = static_cast<float>(g_eye_tpl[i * 4 + 2]) / 255.f;

                const float fl = std::clamp((lum - 0.34f) * 1.18f + 0.44f, 0.04f, 1.f) * 1.18f * light_mul * limbal;
                const float hi = std::clamp((lum - 0.56f) / 0.36f, 0.f, 1.f) * 0.26f * light_mul;

                float nr = std::clamp(trgb[0] * fl + hi * (0.45f + 0.55f * trgb[0]), 0.f, 1.f);
                float ng = std::clamp(trgb[1] * fl + hi * (0.45f + 0.55f * trgb[1]), 0.f, 1.f);
                float nb = std::clamp(trgb[2] * fl + hi * (0.45f + 0.55f * trgb[2]), 0.f, 1.f);

                const float br = static_cast<float>(g_eye_base_rgb[i * 3 + 0]) / 255.f;
                const float bg = static_cast<float>(g_eye_base_rgb[i * 3 + 1]) / 255.f;
                const float bb = static_cast<float>(g_eye_base_rgb[i * 3 + 2]) / 255.f;

                const float pup_k = 1.f - 0.96f * pw;
                const float fr = std::clamp((br * (1.f - iw) + nr * iw) * pup_k, 0.f, 1.f);
                const float fg = std::clamp((bg * (1.f - iw) + ng * iw) * pup_k, 0.f, 1.f);
                const float fb = std::clamp((bb * (1.f - iw) + nb * iw) * pup_k, 0.f, 1.f);

                cur[i * 4 + 0] = static_cast<uint8_t>(std::lround(fr * 255.f));
                cur[i * 4 + 1] = static_cast<uint8_t>(std::lround(fg * 255.f));
                cur[i * 4 + 2] = static_cast<uint8_t>(std::lround(fb * 255.f));
                cur[i * 4 + 3] = a_u8;
            }
        }
    }

    // Patch ONLY center iris blocks across mips 0..5 (outer sclera stays 100% bit-exact 429453b7a2eb9980.dds!)
    UINT dim = 256;
    std::vector<uint8_t> next_mip;
    for (UINT m = 0; m < 6; ++m) {
        UINT w, h, rows, lin_pitch; size_t dds_off;
        mip_info(512, m, 16, w, h, rows, lin_pitch, dds_off);
        const UINT nb = dim / 4u;         // blocks along center patch side (64, 32, 16, 8, 4, 2)
        const UINT off_b = (w / 4u - nb) / 2u; // center block offset (32, 16, 8, 4, 2, 1)
        for (UINT by = 0; by < nb; ++by) {
            for (UINT bx = 0; bx < nb; ++bx) {
                uint8_t px[16][4];
                uint8_t max_a = 0;
                for (UINT py = 0; py < 4; ++py) {
                    const size_t row_i = size_t(by * 4u + py) * dim + size_t(bx * 4u);
                    for (UINT px_i = 0; px_i < 4; ++px_i) {
                        const uint8_t* p = &cur[(row_i + px_i) * 4u];
                        px[py * 4u + px_i][0] = p[0];
                        px[py * 4u + px_i][1] = p[1];
                        px[py * 4u + px_i][2] = p[2];
                        px[py * 4u + px_i][3] = p[3];
                        if (p[3] > max_a) max_a = p[3];
                    }
                }
                // CRITICAL: If all 16 pixels in this block have alpha == 0 (pure sclera), keep original Rockstar block untouched!
                if (max_a == 0) continue;
                uint8_t* dst_blk = g_eye_synth_dds.data() + dds_off +
                                   size_t(off_b + by) * lin_pitch + size_t(off_b + bx) * 16u;
                encode_bc7_mode6_block(px, dst_blk);
            }
        }
        // 2x2 box-filter downsample center patch for next mip
        if (dim > 8) {
            const UINT nd = dim / 2u;
            next_mip.resize(size_t(nd) * nd * 4u);
            for (UINT y = 0; y < nd; ++y) {
                for (UINT x = 0; x < nd; ++x) {
                    const uint8_t* p00 = &cur[(size_t(y * 2u) * dim + x * 2u) * 4u];
                    const uint8_t* p10 = &cur[(size_t(y * 2u) * dim + x * 2u + 1u) * 4u];
                    const uint8_t* p01 = &cur[(size_t(y * 2u + 1u) * dim + x * 2u) * 4u];
                    const uint8_t* p11 = &cur[(size_t(y * 2u + 1u) * dim + x * 2u + 1u) * 4u];
                    uint8_t* o = &next_mip[(size_t(y) * nd + x) * 4u];
                    for (int c = 0; c < 4; ++c)
                        o[c] = static_cast<uint8_t>((unsigned(p00[c]) + p10[c] + p01[c] + p11[c] + 2u) >> 2);
                }
            }
            cur.swap(next_mip);
            dim = nd;
        }
    }
    g_eye_synth_dirty = false;
}

bool ensure_readback_locked(ID3D12GraphicsCommandList* cl)
{
    if (g_rb_buf && g_rb_mapped) return true;
    if (!g_dev) {
        if (FAILED(cl->GetDevice(IID_PPV_ARGS(&g_dev))) || !g_dev) return false;
    }
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = kRbBytes;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.Format = DXGI_FORMAT_UNKNOWN;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd,
                                              D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                              IID_PPV_ARGS(&g_rb_buf))) || !g_rb_buf)
        return false;
    D3D12_RANGE rr{0, kRbBytes};
    void* p = nullptr;
    if (FAILED(map_res(g_rb_buf, 0, &rr, &p)) || !p) return false;
    g_rb_mapped = static_cast<uint8_t*>(p);
    std::memset(g_rb_mapped, 0, kRbBytes);
    if (g_log) g_log("D3D12Tex: 64KB GPU readback ring ready (for DEFAULT-heap skin & eye texture capture)");
    return true;
}

bool ensure_upload_pipeline_locked()
{
    if (g_up_buf && g_up_list && g_up_alloc && g_up_mapped && g_up_fence) return true;
    if (!g_dev) {
        ID3D12Resource* any_res = g_albedo_res ? g_albedo_res : (g_normal_res ? g_normal_res : (g_eyes[0].res ? g_eyes[0].res : g_eyes[1].res));
        if (!any_res || FAILED(any_res->GetDevice(IID_PPV_ARGS(&g_dev))) || !g_dev) return false;
    }
    if (!g_up_alloc && FAILED(g_dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&g_up_alloc))))
        return false;
    if (!g_up_list) {
        if (FAILED(g_dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_up_alloc, nullptr, IID_PPV_ARGS(&g_up_list))))
            return false;
        g_up_list->Close();
    }
    if (!g_up_buf) {
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC bd{};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = kUpBufSize;
        bd.Height = 1;
        bd.DepthOrArraySize = 1;
        bd.MipLevels = 1;
        bd.Format = DXGI_FORMAT_UNKNOWN;
        bd.SampleDesc.Count = 1;
        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd,
                                                  D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                  IID_PPV_ARGS(&g_up_buf))))
            return false;
        D3D12_RANGE rr{0, 0};
        void* p = nullptr;
        if (FAILED(map_res(g_up_buf, 0, &rr, &p)) || !p) return false;
        g_up_mapped = static_cast<uint8_t*>(p);
    }
    if (!g_up_fence) {
        if (FAILED(g_dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_up_fence))))
            return false;
        g_up_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    }
    return true;
}

void record_texture_upload(ID3D12GraphicsCommandList* cl, ID3D12Resource* dst_res,
                           UINT base_dim, UINT max_mips,
                           DXGI_FORMAT fmt, UINT res_mips, UINT slice_base, UINT bsz,
                           const std::vector<uint8_t>& dds, size_t& up_cursor, UINT start_mip = 0)
{
    const UINT avail_mips = (max_mips > start_mip) ? (max_mips - start_mip) : 0;
    const UINT use_mips = std::min<UINT>(res_mips, avail_mips);
    const D3D12_RESOURCE_STATES kShaderState =
        static_cast<D3D12_RESOURCE_STATES>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
                                           D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    D3D12_RESOURCE_BARRIER b0{};
    b0.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b0.Transition.pResource = dst_res;
    b0.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b0.Transition.StateBefore = kShaderState;
    b0.Transition.StateAfter  = D3D12_RESOURCE_STATE_COPY_DEST;
    cl->ResourceBarrier(1, &b0);

    for (UINT m = 0; m < use_mips; ++m) {
        UINT w, h, rows, lin_pitch; size_t dds_off;
        mip_info(base_dim, start_mip + m, bsz, w, h, rows, lin_pitch, dds_off);
        if (dds_off + size_t(rows) * lin_pitch > dds.size()) break;
        up_cursor = (up_cursor + 511u) & ~size_t(511u);
        const UINT aligned_pitch = (lin_pitch + 255u) & ~255u;
        const size_t need = size_t(rows) * aligned_pitch;
        if (up_cursor + need > kUpBufSize) break;
        for (UINT r = 0; r < rows; ++r) {
            std::memcpy(g_up_mapped + up_cursor + size_t(r) * aligned_pitch,
                        dds.data() + dds_off + size_t(r) * lin_pitch, lin_pitch);
        }
        D3D12_TEXTURE_COPY_LOCATION dst_loc{};
        dst_loc.pResource = dst_res;
        dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst_loc.SubresourceIndex = slice_base + m;

        D3D12_TEXTURE_COPY_LOCATION src_loc{};
        src_loc.pResource = g_up_buf;
        src_loc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src_loc.PlacedFootprint.Offset = up_cursor;
        src_loc.PlacedFootprint.Footprint.Format = fmt;
        src_loc.PlacedFootprint.Footprint.Width = std::max(4u, w);
        src_loc.PlacedFootprint.Footprint.Height = std::max(4u, h);
        src_loc.PlacedFootprint.Footprint.Depth = 1;
        src_loc.PlacedFootprint.Footprint.RowPitch = aligned_pitch;

        g_orig_copy_tex(cl, &dst_loc, 0, 0, 0, &src_loc, nullptr);
        up_cursor += need;
    }

    D3D12_RESOURCE_BARRIER b1 = b0;
    b1.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b1.Transition.StateAfter  = kShaderState;
    cl->ResourceBarrier(1, &b1);
}

void STDMETHODCALLTYPE detour_CopyTextureRegion(
    ID3D12GraphicsCommandList* self,
    const D3D12_TEXTURE_COPY_LOCATION* pDst,
    UINT DstX, UINT DstY, UINT DstZ,
    const D3D12_TEXTURE_COPY_LOCATION* pSrc,
    const D3D12_BOX* pSrcBox)
{
    if (pDst && pSrc && pDst->Type == D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX &&
        pSrc->Type == D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT && pDst->pResource && pSrc->pResource) {
        // Always watch Lucia's texture uploads (only 1024x1024 BC1/BC5 and 512x512 BC7 qualify),
        // so when the game re-streams her face/eyes into a NEW texture we follow it instead of
        // writing into a stale, freed one.
        const bool need_alb  = (pDst->pResource != g_albedo_res);
        const bool need_nrm  = (pDst->pResource != g_normal_res);
        const bool need_eyes = (pDst->pResource != g_eyes[0].res) && (pDst->pResource != g_eyes[1].res);
        if (need_alb || need_nrm || need_eyes) {
            const D3D12_RESOURCE_DESC dd = get_res_desc(pDst->pResource);
            if (dd.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) {
                const UINT sub = pDst->SubresourceIndex;
                const bool is_mip0 = (dd.MipLevels > 0) && ((sub % dd.MipLevels) == 0);
                const auto& fp = pSrc->PlacedFootprint.Footprint;

                if ((need_alb || need_nrm) && is_mip0 && dd.Width == 1024 && dd.Height == 1024 && dd.MipLevels == 9) {
                    const bool bc1 = need_alb && is_bc1_fmt(dd.Format);
                    const bool bc5 = need_nrm && is_bc5_fmt(dd.Format);
                    const UINT min_rp = bc1 ? 2048u : 4096u;
                    if ((bc1 || bc5) && fp.Width == 1024 && fp.Height == 1024 && fp.RowPitch >= min_rp) {
                        const uint64_t src_off = pSrc->PlacedFootprint.Offset +
                                                 uint64_t(kTeethBy) * uint64_t(fp.RowPitch) +
                                                 uint64_t(bc1 ? kAlbRowByteOff : kNrmRowByteOff);
                        std::lock_guard<std::mutex> lock(g_mtx);
                        if (ensure_readback_locked(self)) {
                            const uint32_t slot = (g_rb_cursor++) % kRbSlots;
                            std::memset(g_rb_mapped + size_t(slot) * 16, 0, 16);
                            copy_buf_region(self, g_rb_buf, uint64_t(slot) * 16, pSrc->pResource, src_off, 16);
                            pDst->pResource->AddRef(); // keep alive until probe resolves
                            g_probes.push_back({pDst->pResource, dd, fp.Format, sub, slot,
                                                bc1 ? PROBE_SKIN_BC1 : PROBE_SKIN_BC5, GetTickCount64()});
                            g_pending_probes_cnt.store(static_cast<uint32_t>(g_probes.size()), std::memory_order_release);
                            g_total_probes.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                }
                else if (g_has_512_sigs.load(std::memory_order_relaxed) && is_mip0 && dd.Width == 512 && dd.Height == 512 && dd.MipLevels == 8 &&
                         (is_bc1_fmt(dd.Format) || is_bc5_fmt(dd.Format))) {
                    const bool bc1 = is_bc1_fmt(dd.Format) && (pDst->pResource != g_albedo512_res);
                    const bool bc5 = is_bc5_fmt(dd.Format) && (pDst->pResource != g_normal512_res);
                    const UINT min_rp = bc1 ? 1024u : 2048u;
                    if ((bc1 || bc5) && fp.Width == 512 && fp.Height == 512 && fp.RowPitch >= min_rp) {
                        const uint64_t src_off = pSrc->PlacedFootprint.Offset +
                                                 uint64_t(kTeethBy512) * uint64_t(fp.RowPitch) +
                                                 uint64_t(bc1 ? kAlbRowByte512 : kNrmRowByte512);
                        std::lock_guard<std::mutex> lock(g_mtx);
                        if (ensure_readback_locked(self)) {
                            const uint32_t slot = (g_rb_cursor++) % kRbSlots;
                            std::memset(g_rb_mapped + size_t(slot) * 16, 0, 16);
                            copy_buf_region(self, g_rb_buf, uint64_t(slot) * 16, pSrc->pResource, src_off, 16);
                            pDst->pResource->AddRef();
                            g_probes.push_back({pDst->pResource, dd, fp.Format, sub, slot,
                                                bc1 ? PROBE_SKIN512_BC1 : PROBE_SKIN512_BC5, GetTickCount64()});
                            g_pending_probes_cnt.store(static_cast<uint32_t>(g_probes.size()), std::memory_order_release);
                            g_total_probes.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                }
                else if (need_eyes && is_mip0 && dd.Width == 512 && dd.Height == 512 && dd.MipLevels == 8 && is_bc7_fmt(dd.Format)) {
                    if (fp.Width == 512 && fp.Height == 512 && fp.RowPitch >= 2048u) {
                        const uint64_t src_off = pSrc->PlacedFootprint.Offset +
                                                 uint64_t(kEyeBy) * uint64_t(fp.RowPitch) +
                                                 uint64_t(kEyeRowByteOff);
                        std::lock_guard<std::mutex> lock(g_mtx);
                        if (ensure_readback_locked(self)) {
                            const uint32_t slot = (g_rb_cursor++) % kRbSlots;
                            std::memset(g_rb_mapped + size_t(slot) * 16, 0, 16);
                            copy_buf_region(self, g_rb_buf, uint64_t(slot) * 16, pSrc->pResource, src_off, 16);
                            pDst->pResource->AddRef(); // keep alive until probe resolves
                            g_probes.push_back({pDst->pResource, dd, fp.Format, sub, slot, PROBE_EYE_BC7, GetTickCount64()});
                            g_pending_probes_cnt.store(static_cast<uint32_t>(g_probes.size()), std::memory_order_release);
                            g_total_probes.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                }
            }
        }
    }
    g_orig_copy_tex(self, pDst, DstX, DstY, DstZ, pSrc, pSrcBox);
}

void poll_readback_probes_locked()
{
    if (g_probes.empty() || !g_rb_mapped) return;
    const uint64_t now_ms = GetTickCount64();
    size_t keep = 0;
    for (size_t i = 0; i < g_probes.size(); ++i) {
        const auto& pr = g_probes[i];
        if (now_ms < pr.submit_ms + 120ull) {
            g_probes[keep++] = pr;
            continue;
        }
        uint64_t q0 = 0, q1 = 0;
        std::memcpy(&q0, g_rb_mapped + size_t(pr.slot) * 16, 8);
        std::memcpy(&q1, g_rb_mapped + size_t(pr.slot) * 16 + 8, 8);
        if (q0 == 0 && q1 == 0 && now_ms < pr.submit_ms + 1500ull) {
            g_probes[keep++] = pr;
            continue;
        }
        if (pr.kind == PROBE_SKIN_BC1 && q0 == kAlbSig0 && q1 == kAlbSig1) {
            hold_res(g_albedo_res, pr.dst_res);
            g_albedo_desc = pr.dd;
            g_albedo_copy_fmt = pr.copy_fmt;
            g_albedo_slice_base = pr.slice_base;
            g_alb_captured.store(true, std::memory_order_relaxed);
            g_swap_pending.store(true, std::memory_order_release);
            if (g_log) g_log("D3D12Tex: *** CAPTURED LUCIA ALBEDO VIA GPU READBACK *** res=0x%016llX fmt=%u copyFmt=%u sub=%u",
                             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(g_albedo_res)),
                             static_cast<unsigned>(pr.dd.Format), static_cast<unsigned>(pr.copy_fmt), pr.slice_base);
        } else if (pr.kind == PROBE_SKIN_BC5 && q0 == kNrmSig0 && q1 == kNrmSig1) {
            hold_res(g_normal_res, pr.dst_res);
            g_normal_desc = pr.dd;
            g_normal_copy_fmt = pr.copy_fmt;
            g_normal_slice_base = pr.slice_base;
            g_nrm_captured.store(true, std::memory_order_relaxed);
            g_swap_pending.store(true, std::memory_order_release);
            if (g_log) g_log("D3D12Tex: *** CAPTURED LUCIA NORMAL VIA GPU READBACK *** res=0x%016llX fmt=%u copyFmt=%u sub=%u",
                             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(g_normal_res)),
                             static_cast<unsigned>(pr.dd.Format), static_cast<unsigned>(pr.copy_fmt), pr.slice_base);
        } else if (pr.kind == PROBE_SKIN512_BC1 && g_alb512_sig0 && q0 == g_alb512_sig0 && q1 == g_alb512_sig1) {
            hold_res(g_albedo512_res, pr.dst_res);
            g_albedo512_desc = pr.dd;
            g_albedo512_copy_fmt = pr.copy_fmt;
            g_albedo512_slice_base = pr.slice_base;
            g_swap_pending.store(true, std::memory_order_release);
            if (g_log) g_log("D3D12Tex: *** CAPTURED LUCIA 512x512 ALBEDO *** res=0x%016llX",
                             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(g_albedo512_res)));
        } else if (pr.kind == PROBE_SKIN512_BC5 && g_nrm512_sig0 && q0 == g_nrm512_sig0 && q1 == g_nrm512_sig1) {
            hold_res(g_normal512_res, pr.dst_res);
            g_normal512_desc = pr.dd;
            g_normal512_copy_fmt = pr.copy_fmt;
            g_normal512_slice_base = pr.slice_base;
            g_swap_pending.store(true, std::memory_order_release);
            if (g_log) g_log("D3D12Tex: *** CAPTURED LUCIA 512x512 NORMAL *** res=0x%016llX",
                             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(g_normal512_res)));
        } else if (pr.kind == PROBE_EYE_BC7 && q0 == kEye0Sig0 && q1 == kEye0Sig1) {
            hold_res(g_eyes[0].res, pr.dst_res);
            g_eyes[0].desc = pr.dd; g_eyes[0].copy_fmt = pr.copy_fmt; g_eyes[0].slice_base = pr.slice_base;
            g_eye0_captured.store(true, std::memory_order_relaxed);
            if (g_eye_hue_val > 0) g_eye_swap_pending.store(true, std::memory_order_release);
            if (g_log) g_log("D3D12Tex: *** CAPTURED LUCIA EYEBALL #0 (794f6d1c8c269f94) *** res=0x%016llX fmt=%u sub=%u",
                             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(pr.dst_res)),
                             static_cast<unsigned>(pr.dd.Format), pr.slice_base);
        } else if (pr.kind == PROBE_EYE_BC7 && q0 == kEye1Sig0 && q1 == kEye1Sig1) {
            hold_res(g_eyes[1].res, pr.dst_res);
            g_eyes[1].desc = pr.dd; g_eyes[1].copy_fmt = pr.copy_fmt; g_eyes[1].slice_base = pr.slice_base;
            g_eye1_captured.store(true, std::memory_order_relaxed);
            if (g_eye_hue_val > 0) g_eye_swap_pending.store(true, std::memory_order_release);
            if (g_log) g_log("D3D12Tex: *** CAPTURED LUCIA EYEBALL #1 (429453b7a2eb9980) *** res=0x%016llX fmt=%u sub=%u",
                             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(pr.dst_res)),
                             static_cast<unsigned>(pr.dd.Format), pr.slice_base);
        }
        if (pr.dst_res) pr.dst_res->Release(); // drop the probe's temporary reference
    }
    g_probes.resize(keep);
    g_pending_probes_cnt.store(static_cast<uint32_t>(g_probes.size()), std::memory_order_release);
}

void STDMETHODCALLTYPE detour_ExecuteCommandLists(
    ID3D12CommandQueue* self, UINT NumLists, ID3D12CommandList* const* ppLists)
{
    // Zero idle work: a pending swap only wakes us up while we actually hold a target texture.
    const bool has_work = (g_pending_probes_cnt.load(std::memory_order_acquire) > 0) ||
                          (g_swap_pending.load(std::memory_order_acquire) && (g_albedo_res || g_normal_res || g_albedo512_res || g_normal512_res)) ||
                          (g_eye_swap_pending.load(std::memory_order_acquire) && (g_eyes[0].res || g_eyes[1].res));
    if (has_work && self && get_queue_desc(self).Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
        std::lock_guard<std::mutex> lock(g_mtx);
        if (!g_probes.empty()) poll_readback_probes_locked();

        const bool want_skin = g_swap_pending.exchange(false, std::memory_order_relaxed);
        const bool want_eye  = g_eye_swap_pending.exchange(false, std::memory_order_relaxed);
        if (want_skin || want_eye) {
            // Never touch a texture the game has already released (streamed out).
            // The next time the game uploads Lucia's face/eyes we re-capture automatically.
            if (g_albedo_res && !game_still_owns(g_albedo_res)) {
                g_alb_captured.store(false, std::memory_order_relaxed);
                if (g_log) g_log("D3D12Tex: albedo texture was streamed out by game -> dropped, will re-capture");
            }
            if (g_normal_res && !game_still_owns(g_normal_res)) {
                g_nrm_captured.store(false, std::memory_order_relaxed);
                if (g_log) g_log("D3D12Tex: normal texture was streamed out by game -> dropped, will re-capture");
            }
            if (g_albedo512_res && !game_still_owns(g_albedo512_res)) {
                if (g_log) g_log("D3D12Tex: 512x512 albedo streamed out -> dropped");
            }
            if (g_normal512_res && !game_still_owns(g_normal512_res)) {
                if (g_log) g_log("D3D12Tex: 512x512 normal streamed out -> dropped");
            }
            for (int e = 0; e < 2; ++e) {
                if (g_eyes[e].res && !game_still_owns(g_eyes[e].res)) {
                    (e == 0 ? g_eye0_captured : g_eye1_captured).store(false, std::memory_order_relaxed);
                    if (g_log) g_log("D3D12Tex: eye texture #%d was streamed out by game -> dropped, will re-capture", e);
                }
            }
            // Remember the request so it re-applies on the freshly captured texture.
            if (want_skin && !g_albedo_res && !g_normal_res && !g_albedo512_res && !g_normal512_res)
                g_swap_pending.store(true, std::memory_order_relaxed);
            if (want_eye && !g_eyes[0].res && !g_eyes[1].res) g_eye_swap_pending.store(true, std::memory_order_relaxed);
            const std::vector<uint8_t>& alb = (g_has_custom_want && g_want_alb.size() == kAlbTotalBytes) ? g_want_alb : g_vanilla_alb;
            const std::vector<uint8_t>& nrm = (g_has_custom_want && g_want_nrm.size() == kNrmTotalBytes) ? g_want_nrm : g_vanilla_nrm;
            const bool do_alb    = want_skin && (g_albedo_res != nullptr && alb.size() == kAlbTotalBytes);
            const bool do_nrm    = want_skin && (g_normal_res != nullptr && nrm.size() == kNrmTotalBytes);
            const bool do_alb512 = want_skin && (g_albedo512_res != nullptr && alb.size() == kAlbTotalBytes);
            const bool do_nrm512 = want_skin && (g_normal512_res != nullptr && nrm.size() == kNrmTotalBytes);

            bool do_eye0 = false, do_eye1 = false;
            if (want_eye && g_eye_pack_loaded && (g_eyes[0].res || g_eyes[1].res)) {
                if (g_eye_synth_dirty || g_eye_synth_dds.size() != kEyeTotalBytes)
                    synthesize_eye_dds_locked();
                if (g_eye_synth_dds.size() == kEyeTotalBytes) {
                    do_eye0 = (g_eyes[0].res != nullptr);
                    do_eye1 = (g_eyes[1].res != nullptr);
                }
            }

            if ((do_alb || do_nrm || do_alb512 || do_nrm512 || do_eye0 || do_eye1) && ensure_upload_pipeline_locked()) {
                if (g_up_fence && g_up_fence_val > 0 && g_up_fence->GetCompletedValue() < g_up_fence_val) {
                    if (g_up_event && SUCCEEDED(g_up_fence->SetEventOnCompletion(g_up_fence_val, g_up_event)))
                        WaitForSingleObject(g_up_event, 200);
                }
                const HRESULT hrA = g_up_alloc->Reset();
                const HRESULT hrL = SUCCEEDED(hrA) ? g_up_list->Reset(g_up_alloc, nullptr) : hrA;
                if (SUCCEEDED(hrL)) {
                    size_t cursor = 0;
                    if (do_alb)
                        record_texture_upload(g_up_list, g_albedo_res, 1024, kSkinMipCount,
                                              g_albedo_copy_fmt, g_albedo_desc.MipLevels, g_albedo_slice_base, 8, alb, cursor, 0);
                    if (do_nrm)
                        record_texture_upload(g_up_list, g_normal_res, 1024, kSkinMipCount,
                                              g_normal_copy_fmt, g_normal_desc.MipLevels, g_normal_slice_base, 16, nrm, cursor, 0);
                    if (do_alb512)
                        record_texture_upload(g_up_list, g_albedo512_res, 1024, kSkinMipCount,
                                              g_albedo512_copy_fmt, g_albedo512_desc.MipLevels, g_albedo512_slice_base, 8, alb, cursor, 1);
                    if (do_nrm512)
                        record_texture_upload(g_up_list, g_normal512_res, 1024, kSkinMipCount,
                                              g_normal512_copy_fmt, g_normal512_desc.MipLevels, g_normal512_slice_base, 16, nrm, cursor, 1);
                    if (do_eye0)
                        record_texture_upload(g_up_list, g_eyes[0].res, 512, kEyeMipCount,
                                              g_eyes[0].copy_fmt, g_eyes[0].desc.MipLevels, g_eyes[0].slice_base, 16,
                                              g_eye_synth_dds, cursor);
                    if (do_eye1)
                        record_texture_upload(g_up_list, g_eyes[1].res, 512, kEyeMipCount,
                                              g_eyes[1].copy_fmt, g_eyes[1].desc.MipLevels, g_eyes[1].slice_base, 16,
                                              g_eye_synth_dds, cursor);

                    if (SUCCEEDED(g_up_list->Close())) {
                        ID3D12CommandList* one[1] = { g_up_list };
                        g_orig_exec(self, 1, one);
                        if (g_up_fence) self->Signal(g_up_fence, ++g_up_fence_val);
                        if (g_log) g_log("D3D12Tex: LIVE GPU SWAP SUBMITTED! alb=%d nrm=%d eye0=%d eye1=%d custom=%d eye_hue=%d eye_lt=%.2f",
                                         do_alb ? 1 : 0, do_nrm ? 1 : 0, do_eye0 ? 1 : 0, do_eye1 ? 1 : 0,
                                         g_has_custom_want ? 1 : 0, g_eye_hue_val, g_eye_light_delta);
                        if ((do_alb || do_nrm) && g_on_swapped) g_on_swapped();
                    }
                } else if (g_log) {
                    g_log("D3D12Tex: upload Reset failed (hrA=0x%08lX hrL=0x%08lX)", hrA, hrL);
                }
            }
        }
    }
    g_orig_exec(self, NumLists, ppLists);
}

} // namespace

void set_vanilla_fallback(const uint8_t* albedo_bc1, size_t albedo_len,
                          const uint8_t* normal_bc5, size_t normal_len)
{
    std::lock_guard<std::mutex> lock(g_mtx);
    if (albedo_bc1 && albedo_len == kAlbTotalBytes) {
        g_vanilla_alb.assign(albedo_bc1, albedo_bc1 + albedo_len);
        // Extract mip-1 (512x512) teeth signature automatically (mip0 = 524288 B, mip1 row pitch = 1024 B)
        const size_t off = 524288u + size_t(kTeethBy512) * 1024u + kAlbRowByte512;
        if (off + 16 <= g_vanilla_alb.size()) {
            std::memcpy(&g_alb512_sig0, g_vanilla_alb.data() + off, 8);
            std::memcpy(&g_alb512_sig1, g_vanilla_alb.data() + off + 8, 8);
        }
    }
    if (normal_bc5 && normal_len == kNrmTotalBytes) {
        g_vanilla_nrm.assign(normal_bc5, normal_bc5 + normal_len);
        // Extract mip-1 (512x512) teeth signature automatically (mip0 = 1048576 B, mip1 row pitch = 2048 B)
        const size_t off = 1048576u + size_t(kTeethBy512) * 2048u + kNrmRowByte512;
        if (off + 16 <= g_vanilla_nrm.size()) {
            std::memcpy(&g_nrm512_sig0, g_vanilla_nrm.data() + off, 8);
            std::memcpy(&g_nrm512_sig1, g_vanilla_nrm.data() + off + 8, 8);
        }
    }
    if (g_alb512_sig0 && g_nrm512_sig0)
        g_has_512_sigs.store(true, std::memory_order_release);
}

bool load_eye_pack(const wchar_t* path)
{
    if (!path || !path[0]) return false;
    FILE* f = _wfopen(path, L"rb");
    if (!f) return false;
    struct Lfe2Hdr { char magic[4]; uint32_t ver, dds_bytes, reserved; } hdr{};
    bool ok = false;
    if (std::fread(&hdr, sizeof(hdr), 1, f) == 1 &&
        std::memcmp(hdr.magic, "LFE2", 4) == 0 &&
        hdr.ver == 2 && hdr.dds_bytes == kEyeTotalBytes) {
        std::vector<uint8_t> base_dds(kEyeTotalBytes);
        std::vector<uint8_t> tpl(256u * 256u * 4u);
        std::vector<uint8_t> base_rgb(256u * 256u * 3u);
        std::vector<uint8_t> ellie_rgba(256u * 256u * 4u);
        std::vector<uint8_t> ice_rgba(256u * 256u * 4u);
        std::vector<uint8_t> silv_rgba(256u * 256u * 4u);
        if (std::fread(base_dds.data(), 1, base_dds.size(), f) == base_dds.size() &&
            std::fread(tpl.data(), 1, tpl.size(), f) == tpl.size() &&
            std::fread(base_rgb.data(), 1, base_rgb.size(), f) == base_rgb.size() &&
            std::fread(ellie_rgba.data(), 1, ellie_rgba.size(), f) == ellie_rgba.size() &&
            std::fread(ice_rgba.data(), 1, ice_rgba.size(), f) == ice_rgba.size() &&
            std::fread(silv_rgba.data(), 1, silv_rgba.size(), f) == silv_rgba.size()) {
            std::lock_guard<std::mutex> lock(g_mtx);
            g_eye_base_dds   = std::move(base_dds);
            g_eye_tpl        = std::move(tpl);
            g_eye_base_rgb   = std::move(base_rgb);
            g_eye_ellie_rgba = std::move(ellie_rgba);
            g_eye_ice_rgba   = std::move(ice_rgba);
            g_eye_silv_rgba  = std::move(silv_rgba);
            g_eye_pack_loaded = true;
            g_eye_synth_dirty = true;
            ok = true;
        }
    }
    std::fclose(f);
    return ok;
}

void request_swap(const uint8_t* albedo_bc1, size_t albedo_len,
                  const uint8_t* normal_bc5, size_t normal_len)
{
    {
        std::lock_guard<std::mutex> lock(g_mtx);
        if (albedo_bc1 && albedo_len == kAlbTotalBytes) {
            g_want_alb.assign(albedo_bc1, albedo_bc1 + albedo_len);
            g_has_custom_want = true;
        } else {
            g_want_alb.clear();
            g_has_custom_want = false;
        }
        if (normal_bc5 && normal_len == kNrmTotalBytes) {
            g_want_nrm.assign(normal_bc5, normal_bc5 + normal_len);
        } else {
            g_want_nrm.clear();
        }
    }
    g_swap_pending.store(true, std::memory_order_release);
}

void set_eye_appearance(int hue_val, float light_delta)
{
    hue_val = std::clamp(hue_val, 0, 360);
    light_delta = std::clamp(light_delta, -0.50f, 0.50f);
    {
        std::lock_guard<std::mutex> lock(g_mtx);
        if (g_eye_hue_val == hue_val && std::fabs(g_eye_light_delta - light_delta) < 0.005f)
            return;
        g_eye_hue_val = hue_val;
        g_eye_light_delta = light_delta;
        g_eye_synth_dirty = true;
    }
    g_eye_swap_pending.store(true, std::memory_order_release);
}

bool is_albedo_captured() { return g_alb_captured.load(std::memory_order_relaxed); }
bool is_normal_captured() { return g_nrm_captured.load(std::memory_order_relaxed); }
bool is_eye_captured()    { return g_eye0_captured.load(std::memory_order_relaxed) || g_eye1_captured.load(std::memory_order_relaxed); }

void init(void (*log_fn)(const char*, ...), void (*on_skin_swapped_cb)())
{
    g_log = log_fn;
    g_on_swapped = on_skin_swapped_cb;

    HMODULE hD3D12 = GetModuleHandleW(L"d3d12.dll");
    if (!hD3D12) hD3D12 = LoadLibraryW(L"d3d12.dll");
    if (!hD3D12) return;

    using FnCreateDev = HRESULT (WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
    auto fnCreate = reinterpret_cast<FnCreateDev>(GetProcAddress(hD3D12, "D3D12CreateDevice"));
    if (!fnCreate) return;

    ID3D12Device* dev = nullptr;
    if (FAILED(fnCreate(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev))) || !dev) return;

    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ID3D12CommandQueue* q = nullptr;
    ID3D12CommandAllocator* alloc = nullptr;
    ID3D12GraphicsCommandList* cl = nullptr;

    void* fn_copy_tex = nullptr;
    void* fn_exec = nullptr;

    if (SUCCEEDED(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&q))) && q)
        fn_exec = vtbl_of(q)[10];
    if (SUCCEEDED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc))) && alloc) {
        if (SUCCEEDED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, nullptr, IID_PPV_ARGS(&cl))) && cl) {
            fn_copy_tex = vtbl_of(cl)[16];
            cl->Close();
        }
    }
    if (cl) cl->Release();
    if (alloc) alloc->Release();
    if (q) q->Release();
    dev->Release();

    int hooked = 0;
    if (fn_copy_tex && MH_CreateHook(fn_copy_tex, reinterpret_cast<LPVOID>(&detour_CopyTextureRegion), reinterpret_cast<LPVOID*>(&g_orig_copy_tex)) == MH_OK &&
        MH_EnableHook(fn_copy_tex) == MH_OK) ++hooked;
    if (fn_exec && MH_CreateHook(fn_exec, reinterpret_cast<LPVOID>(&detour_ExecuteCommandLists), reinterpret_cast<LPVOID*>(&g_orig_exec)) == MH_OK &&
        MH_EnableHook(fn_exec) == MH_OK) ++hooked;

    if (g_log) g_log("D3D12Tex: GPU-readback live skin & 360-deg BC7 eye swapper ready (%d/2 hooks: copy=%p exec=%p)",
                     hooked, fn_copy_tex, fn_exec);
}

} // namespace d3d12_tex_swap
