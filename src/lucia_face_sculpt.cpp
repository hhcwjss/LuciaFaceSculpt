// LuciaFaceSculpt.dll v6 - Standalone Full 3D Face Sculpting Studio for VODKA (no VISE)
// - Toggle overlay: F6 (keyboard) or RB + D-Pad Down (Xbox/XInput gamepad).
// - Blocks gamepad buttons/D-pad/left-stick from leaking into the game while overlay is open
//   (via MinHook on XInputGetState; keeps right stick free so you can rotate camera!).
// - Full 2D grid gamepad navigation across the entire UI (Language, Presets, Tabs, Sliders, Slots, Save/Rescan):
//   * Up/Down moves between rows; Left/Right moves between buttons (or adjusts slider when on a slider row).
//   * A confirms the focused button; X resets the focused slider to 0; LB/RB quick-switches tabs.
// Target: GTA VI Xbox Series build 1.0.2.1 (SizeOfImage = 184995840, TimeDateStamp = 0x6AF783D4)

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <xinput.h>

#include "mirror_unlock.hpp"
#include "d3d12_tex_swap.h"

#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

// ---- Constants (GTA VI 1.0.2.1) ----------------------------------------------------------------

constexpr uint32_t kTargetImageSize = 184995840u;
constexpr uint32_t kTargetTimestamp = 0x6AF783D4u;
constexpr uint32_t kRvaProbeExec            = 0x03E8DD30u;
constexpr uint32_t kRvaGetFrameCount        = 0x03E85700u;
constexpr uint32_t kRvaPadGetControlNormal  = 0x04BCA980u;
constexpr uint32_t kRvaPadGetControlValue   = 0x04BCAA40u;
constexpr uint32_t kRvaPadIsJustPressed     = 0x04BCF540u;
constexpr uint32_t kRvaPadIsJustReleased    = 0x04BCF5A0u;
constexpr uint32_t kRvaPadIsPressed         = 0x04BCF600u;

// Ped pool & entity GUID RVAs (1.0.2.1)
constexpr uint32_t kRvaPlayerPed            = 0x0AB56E38u;
constexpr uint32_t kRvaPedPool              = 0x0ABB6918u;
constexpr uint32_t kRvaSkSort               = 0x027BF6C0u;
constexpr uint32_t kRvaSkFind               = 0x00ECA500u;
constexpr uint32_t kRvaGameAlloc16          = 0x04F97130u;
constexpr uint32_t kRvaSkBuckets            = 0x0A9D6368u;
constexpr uint32_t kRvaSkNBuckets           = 0x0A9D6370u;
constexpr uint32_t kRvaSkCount              = 0x0A9D6378u;
constexpr uint32_t kRvaSkRecords            = 0x0A9D7548u;
constexpr uint32_t kSkTemplateHash          = 0xA4EEE66Au;
constexpr uint64_t kLuciaModelHash          = 0x6B13B6B43F959856ull;

constexpr uint32_t kRvaHcRamps              = 0x07BDFDC0u;
constexpr uint32_t kRvaHcSets               = 0x07BDFEF0u;
constexpr uint32_t kRvaHcInstGen            = 0x07C17778u;
constexpr uint32_t kRvaHcInstPtr            = 0x07C177A8u;
constexpr uint32_t kHcStockRamp             = 0x2F94D443u;
constexpr uint32_t kPlaceEyebrows           = 0xC9469A2Bu;

struct NativeCallContext {
    uint64_t* args;
    uint64_t* result;
    int32_t arg_count;
    int32_t reserved;
};
using NativeHandler = void (*)(NativeCallContext*);

constexpr uint64_t kFmSigL0         = 0x03d6c42600004042ull; // LOD0: 8983 verts
constexpr uint64_t kLuciaNrm1       = 0x801281ed23f92389ull;
constexpr uint64_t kLuciaNrm2       = 0x801281edbef24a2bull;
constexpr uint64_t kFmSigL1         = 0x0143C82600004042ull; // LOD1: 2958 verts (medium/far 3rd-person!)
constexpr uint64_t kLuciaNrmL1      = 0x800215FF801281EDull;
constexpr uint64_t kFmSigL2         = 0x00B8002600004042ull; // LOD2: 1680 verts (far distance)
constexpr uint64_t kLuciaNrmL2      = 0x800215FF823275C9ull;
constexpr uint64_t kFmSigL3         = 0x0041C42600004042ull; // LOD3: 599 verts (+lo.zdd very far distance)
constexpr uint64_t kLuciaNrmL3      = 0x800215FF81233DB9ull;

// Female modular teeth/gums/oral-cavity quantized mesh signatures (teethmodular_fr1_000_regular_ws00_full)
constexpr uint64_t kTeethSigL0      = 0x00E3002600004042ull; // LOD0: 3628 verts
constexpr uint64_t kTeethNrmL0      = 0x32D4B847B50990DFull;
constexpr uint64_t kTeethSigL1      = 0x0055302600004042ull; // LOD1: 1359 verts
constexpr uint64_t kTeethNrmL1      = 0xB5DA04F9B5D9D8C9ull;

constexpr uintptr_t kRvaFill0       = 0x9B1CC0u;
constexpr uintptr_t kRvaWinA        = 0x9E1DAC0u;
constexpr uintptr_t kRvaWinSize     = 0x9E1DAC8u;
constexpr uintptr_t kRvaWinB        = 0x9E1DAD0u;

// ---- Categories & 29 Bilingual Sliders ---------------------------------------------------------

enum TabId {
    TAB_CHEEK = 0,
    TAB_NOSE,
    TAB_LIPS,
    TAB_JAW,
    TAB_BROW,
    TAB_SKIN,
    TAB_COUNT
};

constexpr const wchar_t* kTabNamesZh[TAB_COUNT] = {
    L"脸颊颧骨", L"鼻子精修", L"嘴唇嘴型", L"下颌下巴", L"眉眼额头", L"肤色眉眼"
};
constexpr const wchar_t* kTabNamesEn[TAB_COUNT] = {
    L"Cheeks", L"Nose", L"Lips", L"Jaw", L"Brow", L"Skin/Eyes"
};

enum SliderId {
    SL_CUSTOM_FACE_SEL = 0,
    SL_CUSTOM_MORPH,
    SL_CHEEK_S,
    SL_NASO_FILL,
    SL_APPLE_CHEEK,
    SL_CHEEK_O,
    SL_CHEEK_U,

    SL_NOSE_ALL_F,
    SL_NOSE_ALL_U,
    SL_NOSE_CURVE,
    SL_NOSE_TIP_S,
    SL_NOSE_W,
    SL_NOSE_L,
    SL_NOSE_U,
    SL_NOSE_B,
    SL_NOSE_BW,

    SL_MOUTH_F,
    SL_PHILTRUM_F,
    SL_LIP_F,
    SL_LIP_UP,
    SL_LIP_LO,
    SL_MOUTH_W,
    SL_MOUTH_SLIT,
    SL_MOUTH_SMILE,

    SL_FACE_SLIM,
    SL_JAW_W,
    SL_JAW_S,
    SL_JAW_U,
    SL_CHIN_F,
    SL_CHIN_W,
    SL_CHIN_U,

    SL_FOREHEAD_F,
    SL_BROW_F,
    SL_BROW_U,
    SL_EYE_TILT,
    SL_TEMPLE_F,

    // Tab 5: Whole-body Seamless Gradient Skin Tone + 3D Eyebrow Style/Color + 360-deg Live Eye Iris
    SL_SKIN_TONE,
    SL_SKIN_WARMTH,
    SL_BROW_STYLE,
    SL_BROW_HUE,
    SL_BROW_LIGHT,
    SL_EYE_HUE,
    SL_EYE_LIGHT,

    SL_COUNT
};

enum ValUnit { UNIT_PCT = 0, UNIT_MM = 1, UNIT_DEG = 2, UNIT_IDX = 3 };

struct SliderDef {
    int tab;
    const char* key;
    const wchar_t* label_zh;
    const wchar_t* label_en;
    float lo;
    float hi;
    int unit;
};

constexpr SliderDef kSliders[SL_COUNT] = {
    {TAB_CHEEK, "custom_face_sel", L"自定义脸模选择 (*.face)", L"Custom Face Model",    0.00f, 32.00f, UNIT_IDX},
    {TAB_CHEEK, "custom_morph",    L"脸模融合强度",            L"Face Morph Strength",  0.00f,  1.20f, UNIT_PCT},
    {TAB_CHEEK, "cheek_s",         L"脸颊丰满度 (抗瘦凹陷)",   L"Cheek Fullness",      -0.30f,  0.45f, UNIT_PCT},
    {TAB_CHEEK, "naso_fill",   L"鼻唇沟 / 嘴角两侧饱满",   L"Nasolabial Fill",        -0.20f,  0.40f, UNIT_PCT},
    {TAB_CHEEK, "apple_cheek", L"苹果肌饱满度",            L"Apple Cheeks",           -0.25f,  0.40f, UNIT_PCT},
    {TAB_CHEEK, "cheek_o",     L"颧骨外扩 / 内收",         L"Cheekbones Out / In",    -0.010f, 0.010f, UNIT_MM},
    {TAB_CHEEK, "cheek_u",     L"颧骨高度",                L"Cheekbone Height",       -0.006f, 0.006f, UNIT_MM},

    {TAB_NOSE,  "nose_all_f",  L"鼻子整体前后 (平顺收放)",     L"Whole Nose Forward/Back", -0.008f,  0.006f, UNIT_MM},
    {TAB_NOSE,  "nose_all_u",  L"鼻子整体上下 (鼻位高低)",     L"Whole Nose Height",       -0.006f,  0.006f, UNIT_MM},
    {TAB_NOSE,  "nose_curve",  L"鼻梁弧度 (负微翘/正驼峰)",    L"Nose Bridge Arch",        -0.005f,  0.005f, UNIT_MM},
    {TAB_NOSE,  "nose_tip_s",  L"鼻头大小 (3D 整体缩放)",      L"Nose Tip Size (3D)",      -0.35f,   0.30f,  UNIT_PCT},
    {TAB_NOSE,  "nose_w",      L"鼻翼宽度 (鼻侧缩窄)",         L"Nostril Width",           -0.35f,   0.30f,  UNIT_PCT},
    {TAB_NOSE,  "nose_l",      L"鼻尖前翘 / 缩短 (联动鼻梁)",  L"Nose Tip Length",         -0.008f,  0.006f, UNIT_MM},
    {TAB_NOSE,  "nose_u",      L"鼻尖高度 (上翘 / 下垂)",      L"Nose Tip Height",         -0.006f,  0.006f, UNIT_MM},
    {TAB_NOSE,  "nose_b",      L"鼻梁 / 山根挺度",             L"Nose Bridge Height",      -0.006f,  0.008f, UNIT_MM},
    {TAB_NOSE,  "nose_bw",     L"鼻梁粗细",                    L"Nose Bridge Width",       -0.30f,   0.30f,  UNIT_PCT},

    {TAB_LIPS,  "mouth_f",     L"下面部/口周整体前后 (含牙齿)", L"Lower Face+Teeth Depth", -0.012f, 0.008f, UNIT_MM},
    {TAB_LIPS,  "philtrum_f",  L"嘴唇凸度微调 (含牙齿同步)",   L"Lip Protrusion (Smooth)",-0.006f, 0.006f, UNIT_MM},
    {TAB_LIPS,  "lip_f",       L"嘴唇整体厚薄",            L"Lip Fullness",           -0.35f,  0.30f, UNIT_PCT},
    {TAB_LIPS,  "lip_up",      L"上唇厚薄",                L"Upper Lip Fullness",     -0.35f,  0.30f, UNIT_PCT},
    {TAB_LIPS,  "lip_lo",      L"下唇厚薄",                L"Lower Lip Fullness",     -0.35f,  0.30f, UNIT_PCT},
    {TAB_LIPS,  "mouth_w",     L"嘴巴宽度",                    L"Mouth Width",             -0.25f,  0.25f, UNIT_PCT},
    {TAB_LIPS,  "mouth_slit",  L"嘴角缝隙 (负收短淡化/正拉宽)", L"Mouth Corner Slit",       -0.50f,  0.50f, UNIT_PCT},
    {TAB_LIPS,  "mouth_smile", L"嘴角微笑上扬",                L"Mouth Corner Smile",      -0.005f, 0.007f, UNIT_MM},

    {TAB_JAW,   "face_slim",   L"整体脸型宽窄 (瓜子脸)",   L"Face Slim / Wide",       -0.12f,  0.12f, UNIT_PCT},
    {TAB_JAW,   "jaw_w",       L"下颌宽度 (收方腮)",       L"Jaw Width",              -0.012f, 0.012f, UNIT_MM},
    {TAB_JAW,   "jaw_s",       L"下颌大小",                L"Jaw Size",               -0.12f,  0.12f, UNIT_PCT},
    {TAB_JAW,   "jaw_u",       L"下颌长度",                L"Jaw Length",             -0.008f, 0.008f, UNIT_MM},
    {TAB_JAW,   "chin_f",      L"下巴前后 (微翘 / 内收)",  L"Chin Forward / Back",    -0.010f, 0.010f, UNIT_MM},
    {TAB_JAW,   "chin_w",      L"下巴宽度 (变尖 / 变圆)",  L"Chin Width",             -0.35f,  0.30f, UNIT_PCT},
    {TAB_JAW,   "chin_u",      L"下巴高度",                L"Chin Height",            -0.008f, 0.008f, UNIT_MM},

    {TAB_BROW,  "forehead_f",  L"额头饱满度",              L"Forehead Fullness",      -0.006f, 0.008f, UNIT_MM},
    {TAB_BROW,  "brow_f",      L"眉骨立体度",              L"Brow Ridge Depth",       -0.005f, 0.007f, UNIT_MM},
    {TAB_BROW,  "brow_u",      L"眉弓高度",                L"Brow Height",            -0.005f, 0.006f, UNIT_MM},
    {TAB_BROW,  "eye_tilt",    L"眼尾 / 眉尾上扬",         L"Outer Eye Tilt",         -0.004f, 0.005f, UNIT_MM},
    {TAB_BROW,  "temple_f",    L"太阳穴饱满度",            L"Temple Fullness",        -0.006f, 0.008f, UNIT_MM},

    {TAB_SKIN,  "skin_tone",   L"全身肤色深浅 (负值变白)",     L"Body+Face Skin Tone",     -1.00f,  1.00f, UNIT_PCT},
    {TAB_SKIN,  "skin_warmth", L"全身肤色冷暖 (负冷正暖)",     L"Skin Warmth / Cool",      -1.00f,  1.00f, UNIT_PCT},
    {TAB_SKIN,  "brow_style",  L"眉毛款式 (全12款实时切换)",   L"Eyebrow Style (All 12)",   0.0f,   11.0f, UNIT_IDX},
    {TAB_SKIN,  "brow_hue",    L"眉毛颜色 (0=原版, 1~360)",    L"Brow Color (0=Off)",       0.0f,  360.0f, UNIT_DEG},
    {TAB_SKIN,  "brow_light",  L"眉毛明暗 (负深黑正浅柔)",     L"Brow Brightness",         -0.50f,  0.50f, UNIT_PCT},
    {TAB_SKIN,  "eye_hue",     L"眼瞳颜色 (0=原版, 360°)",     L"Eye Iris Color (360°)",    0.0f,  360.0f, UNIT_DEG},
    {TAB_SKIN,  "eye_light",   L"眼瞳明暗 (负深邃正通透)",     L"Eye Brightness",          -0.50f,  0.50f, UNIT_PCT},
};

// ---- Logging & Paths ---------------------------------------------------------------------------

std::mutex g_log_mutex;
FILE* g_log_file = nullptr;
wchar_t g_dll_dir[MAX_PATH]{};
wchar_t g_data_dir[MAX_PATH]{};
wchar_t g_ini_path[MAX_PATH]{};

void init_paths(HMODULE self)
{
    wchar_t base[MAX_PATH]{};
    GetModuleFileNameW(self, base, MAX_PATH);
    wcscpy(g_dll_dir, base);
    if (wchar_t* slash = wcsrchr(g_dll_dir, L'\\')) slash[1] = L'\0';
    else g_dll_dir[0] = L'\0';

    swprintf(g_data_dir, MAX_PATH, L"%lsLuciaFaceSculpt\\", g_dll_dir);
    CreateDirectoryW(g_data_dir, nullptr);

    wchar_t log_path[MAX_PATH]{};
    swprintf(log_path, MAX_PATH, L"%lsLuciaFaceSculpt.log", g_data_dir);
    swprintf(g_ini_path, MAX_PATH, L"%lsLuciaFaceSculpt.ini", g_data_dir);

    // Seamless one-time migration from legacy mods\LuciaFaceSculpt.ini if present
    if (GetFileAttributesW(g_ini_path) == INVALID_FILE_ATTRIBUTES) {
        wchar_t legacy_ini[MAX_PATH]{};
        swprintf(legacy_ini, MAX_PATH, L"%lsLuciaFaceSculpt.ini", g_dll_dir);
        if (GetFileAttributesW(legacy_ini) != INVALID_FILE_ATTRIBUTES)
            CopyFileW(legacy_ini, g_ini_path, TRUE);
    }

    g_log_file = _wfopen(log_path, L"w");
}

void logf(const char* fmt, ...)
{
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (!g_log_file) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::fprintf(g_log_file, "[%02u:%02u:%02u.%03u] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(g_log_file, fmt, ap);
    va_end(ap);
    std::fprintf(g_log_file, "\n");
    std::fflush(g_log_file);
}

// Forward declarations for memory helpers and game base
bool safe_read(uintptr_t addr, void* dst, size_t n);
bool safe_write(uintptr_t addr, const void* src, size_t n);
uintptr_t g_game_base = 0;

// ---- Whole-Body Seamless Gradient Skin Tone + Real-Time 3D Eyebrow Color Engine ----------------

struct SkList {
    uint32_t cap, count;
    uint32_t* data;
};
using SkSortFn = void (*)(SkList*, SkList*, SkList*, SkList*, uint64_t, uint64_t, uintptr_t*);
using SkFindFn = uintptr_t (*)(uint32_t);
using GameAlloc16Fn = uintptr_t (*)(size_t);

SkSortFn      g_orig_sk_sort    = nullptr;
NativeHandler g_orig_frame_cnt  = nullptr;

uint32_t joaat32(const char* s)
{
    uint32_t h = 0;
    for (; *s; ++s) {
        unsigned char c = static_cast<unsigned char>(*s);
        if (c >= 'A' && c <= 'Z') c += 32;
        h += c;
        h += (h << 10);
        h ^= (h >> 6);
    }
    h += (h << 3);
    h ^= (h >> 11);
    h += (h << 15);
    return h;
}

template <typename T>
bool rd_mem(uintptr_t addr, T& out)
{
    return safe_read(addr, &out, sizeof(T));
}

bool is_readable_mem(uintptr_t addr, size_t n)
{
    if (addr < 0x10000) return false;
    MEMORY_BASIC_INFORMATION m{};
    if (!VirtualQuery(reinterpret_cast<void*>(addr), &m, sizeof(m))) return false;
    if (m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return (addr - reinterpret_cast<uintptr_t>(m.BaseAddress)) + n <= m.RegionSize;
}

constexpr size_t kSkPre = 0x58, kSkRef = 0x80, kSkLay = 0x60, kSkMat = 0xB0;
constexpr int kSkZones = 5, kSkKinds = 2, kSkN = kSkZones * kSkKinds;
constexpr int kSkZMask = 0x17; // zones 0 (head), 1 (upper), 2 (legs), 4 (neck/hands); skip 3 (hair)
constexpr size_t kSkBlockBytes = 0x10000;

struct SkBlock {
    uintptr_t rec_base;
    uint32_t hash[kSkN];
    uint32_t lay_hash[kSkN];
    uint32_t mat_hash[kSkN];
    uint32_t placed;
    uintptr_t pre[kSkN];
    alignas(16) uint8_t ref[kSkN][kSkRef];
    alignas(16) uint8_t lay[kSkN][kSkLay];
    alignas(16) uint8_t mat[kSkN][kSkMat];
    alignas(16) uint8_t area[1];
};

SkBlock* g_skb_mel  = nullptr;
SkBlock* g_skb_warm = nullptr;
std::mutex g_sk_reg_mutex;
std::atomic<int> g_want_skin_tone{0};   // -100..100
std::atomic<int> g_want_skin_warm{0};   // -100..100
std::atomic<bool> g_skin_dirty{false};
std::atomic<bool> g_skin_force_refresh{false};
std::atomic<int>  g_skin_retry_left{0};
std::atomic<bool> g_brow_force_refresh{false};
std::atomic<bool> g_ped_reloaded{false};
std::atomic<uint64_t> g_lucia_last_app{0};
std::atomic<uint64_t> g_lucia_last_tex{0};
thread_local bool t_sk_rebuilding = false;
alignas(16) uint8_t g_sk_notex[16]{};

bool sk_is_block_live(const SkBlock* block)
{
    if (!block || !block->placed || !g_game_base) return false;
    uintptr_t base = 0;
    if (!rd_mem(g_game_base + kRvaSkRecords, base) || base < 0x10000 || block->rec_base != base)
        return false;
    auto sk_find = reinterpret_cast<SkFindFn>(g_game_base + kRvaSkFind);
    return sk_find(block->hash[0]) == block->pre[0];
}

SkBlock* sk_alloc_block_above(uintptr_t rec_base)
{
    uintptr_t a = rec_base;
    MEMORY_BASIC_INFORMATION m{};
    while (VirtualQuery(reinterpret_cast<void*>(a), &m, sizeof(m)) == sizeof(m)) {
        const uintptr_t rb = reinterpret_cast<uintptr_t>(m.BaseAddress);
        const uintptr_t re = rb + m.RegionSize;
        if (m.State == MEM_FREE) {
            const uintptr_t s = (std::max(a, rb) + 0xFFFFull) & ~0xFFFFull;
            if (s + kSkBlockBytes <= re) {
                if (void* p = VirtualAlloc(reinterpret_cast<void*>(s), kSkBlockBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))
                    return static_cast<SkBlock*>(p);
            }
        }
        if (re <= a) break;
        a = re;
    }
    return nullptr;
}

bool sk_register_one_block(SkBlock*& block, bool warm)
{
    static int fail_log_cnt = 0;
    auto fail = [&](const char* why) {
        if (fail_log_cnt < 6) {
            ++fail_log_cnt;
            logf("skin_register(%s) failed: %s", warm ? "warm" : "mel", why);
        }
        return false;
    };
    if (!g_game_base) return fail("no game base");
    uintptr_t base = 0, buckets = 0;
    uint32_t nb = 0;
    if (!rd_mem(g_game_base + kRvaSkRecords, base) ||
        !rd_mem(g_game_base + kRvaSkBuckets, buckets) ||
        !rd_mem(g_game_base + kRvaSkNBuckets, nb) ||
        base < 0x10000 || buckets < 0x10000 || nb == 0 || nb > 0x100000)
        return fail("preset table not ready");

    auto sk_find = reinterpret_cast<SkFindFn>(g_game_base + kRvaSkFind);
    auto g_alloc = reinterpret_cast<GameAlloc16Fn>(g_game_base + kRvaGameAlloc16);

    const uintptr_t tp = sk_find(kSkTemplateHash);
    if (!tp || !is_readable_mem(tp, kSkPre)) return fail("template preset not found");

    int8_t slots[29]{};
    uintptr_t refs = 0;
    if (!safe_read(tp + 0x18, slots, sizeof(slots)) || slots[12] < 0 ||
        !rd_mem(tp + 0x40, refs) || !is_readable_mem(refs + size_t(slots[12]) * kSkRef, kSkRef))
        return fail("template slot 12 missing");

    const uintptr_t tref = refs + size_t(slots[12]) * kSkRef;
    uintptr_t tlay = 0, tmat = 0;
    if (!rd_mem(tref + 0x60, tlay) || !is_readable_mem(tlay, kSkLay) ||
        !rd_mem(tlay + 0x40, tmat) || !is_readable_mem(tmat, kSkMat))
        return fail("template layer/mat unreadable");

    // If rec_base relocated above our old block (e.g. after death/save reload), allocate a fresh block above base
    if (block) {
        const uintptr_t old_area = reinterpret_cast<uintptr_t>(block->area);
        const bool bad_range = (old_area <= base) || (((old_area - base) / kSkPre) + kSkN >= 0xFFFFFF00ull);
        if (bad_range) {
            logf("skin_register(%s): rec_base relocated (0x%016llX -> 0x%016llX), allocating new block",
                 warm ? "warm" : "mel", static_cast<unsigned long long>(block->rec_base),
                 static_cast<unsigned long long>(base));
            block = nullptr;
        }
    }
    if (!block) {
        block = sk_alloc_block_above(base);
        if (!block) return fail("VirtualAlloc above rec_base failed");
        std::memset(block, 0, kSkBlockBytes);
    }
    SkBlock& B = *block;
    if (!B.placed || B.rec_base != base) {
        B.placed = 0;
        const uintptr_t area = reinterpret_cast<uintptr_t>(B.area);
        const uintptr_t end = reinterpret_cast<uintptr_t>(block) + kSkBlockBytes;
        uintptr_t from = area;
        if (from <= base) return fail("block below rec_base");
        uintptr_t k = (from - base + kSkPre - 1) / kSkPre;
        uintptr_t first = base + k * kSkPre;
        for (int i = 0; i < 8 && (first & 7); ++i) first = base + (++k) * kSkPre;
        if ((first & 7) || first + kSkN * kSkPre > end || k + kSkN > 0xFFFFFFFFull) return fail("no aligned room");
        for (int i = 0; i < kSkN; ++i) B.pre[i] = first + size_t(i) * kSkPre;
        B.rec_base = base;

        for (int z = 0; z < kSkZones; ++z) {
            for (int kind = 0; kind < kSkKinds; ++kind) {
                const int i = z * kSkKinds + kind;
                char nm[64]{};
                std::snprintf(nm, sizeof(nm), "lfs_skin_%s_%d", warm ? (kind ? "cool" : "warm") : (kind ? "light" : "dark"), z);
                B.hash[i] = joaat32(nm);
                std::snprintf(nm, sizeof(nm), "lfs_skin_%s_lay_%d", warm ? (kind ? "cool" : "warm") : (kind ? "light" : "dark"), z);
                B.lay_hash[i] = joaat32(nm);
                std::snprintf(nm, sizeof(nm), "lfs_skin_%s_mat_%d", warm ? (kind ? "cool" : "warm") : (kind ? "light" : "dark"), z);
                B.mat_hash[i] = joaat32(nm);

                uint8_t* m = B.mat[i];
                uint8_t* l = B.lay[i];
                uint8_t* f = B.ref[i];
                auto* p = reinterpret_cast<uint8_t*>(B.pre[i]);
                if (!safe_read(tmat, m, kSkMat) || !safe_read(tlay, l, kSkLay) ||
                    !safe_read(tref, f, kSkRef) || !safe_read(tp, p, kSkPre))
                    return false;

                for (int t = 0; t < 3; ++t) { std::memset(m + t * 0x10, 0, 8); m[t * 0x10 + 8] = 0; }
                const float flush = warm ? (kind ? -0.15f : 0.15f) : 0.f;
                const float dmel  = warm ? 0.f : (kind ? -0.50f : 0.50f);
                const float zero = 0.f, one = 1.f;
                std::memcpy(m + 0x74, &B.mat_hash[i], 4);
                std::memcpy(m + 0x78, &one, 4);
                std::memcpy(m + 0x7C, &zero, 4);
                std::memcpy(m + 0x80, &dmel, 4);
                std::memcpy(m + 0x84, &zero, 4);
                std::memcpy(m + 0x88, &flush, 4);
                std::memcpy(m + 0xA0, &one, 4);
                m[0xA8] = 4;

                std::memset(l + 0x00, 0, 8);
                l[0x08] = 0;
                const uintptr_t mp = reinterpret_cast<uintptr_t>(m);
                std::memcpy(l + 0x40, &mp, 8);
                std::memcpy(l + 0x48, &B.lay_hash[i], 4);
                std::memcpy(l + 0x4C, &B.mat_hash[i], 4);
                std::memcpy(l + 0x50, &one, 4);
                l[0x5C] = 4;
                l[0x5D] = static_cast<uint8_t>(z);

                std::memset(f + 0x18, 0, 8);
                f[0x20] = 0;
                const uintptr_t lp = reinterpret_cast<uintptr_t>(l);
                std::memcpy(f + 0x60, &lp, 8);
                std::memcpy(f + 0x68, &B.lay_hash[i], 4);
                std::memcpy(f + 0x6C, &one, 4);
                const uint8_t slot = warm ? 12 : 13;
                f[0x74] = slot;
                f[0x75] = 1;

                std::memset(p + 0x18, 0xFF, 29);
                p[0x18 + slot] = 0;
                const uint32_t one_u = 1;
                std::memcpy(p + 0x38, &one_u, 4);
                std::memcpy(p + 0x3C, &one_u, 4);
                const uintptr_t fp = reinterpret_cast<uintptr_t>(f);
                std::memcpy(p + 0x40, &fp, 8);
                std::memcpy(p + 0x48, &B.hash[i], 4);
                p[0x50] = static_cast<uint8_t>(z);
            }
        }
        B.placed = 1;
    }

    for (int i = 0; i < kSkN; ++i) {
        if (sk_find(B.hash[i]) == B.pre[i]) continue;
        const uint64_t k = (B.pre[i] - base) / kSkPre;
        const uintptr_t node = g_alloc(0x10);
        if (!node) return false;
        const uint32_t b = B.hash[i] % nb;
        uintptr_t head = 0;
        if (!rd_mem(buckets + size_t(b) * 8, head)) return false;
        *reinterpret_cast<uint32_t*>(node)     = B.hash[i];
        *reinterpret_cast<uint32_t*>(node + 4) = static_cast<uint32_t>(k);
        *reinterpret_cast<uintptr_t*>(node + 8) = head;
        MemoryBarrier();
        InterlockedExchangePointer(reinterpret_cast<void* volatile*>(buckets + size_t(b) * 8), reinterpret_cast<void*>(node));
        InterlockedIncrement(reinterpret_cast<volatile LONG*>(g_game_base + kRvaSkCount));
    }
    logf("skin_register(%s) OK! rec_base=0x%016llX first=0x%016llX",
         warm ? "warm" : "mel", static_cast<unsigned long long>(base), static_cast<unsigned long long>(B.pre[0]));
    return true;
}

bool sk_ensure_registered()
{
    if (sk_is_block_live(g_skb_mel) && sk_is_block_live(g_skb_warm))
        return true;
    std::lock_guard<std::mutex> lock(g_sk_reg_mutex);
    if (!sk_is_block_live(g_skb_mel))  sk_register_one_block(g_skb_mel, false);
    if (!sk_is_block_live(g_skb_warm)) sk_register_one_block(g_skb_warm, true);
    return sk_is_block_live(g_skb_mel);
}

bool sk_is_our_hash(uint32_t h)
{
    if (!h) return false;
    for (int i = 0; i < kSkN; ++i) {
        if ((g_skb_mel && g_skb_mel->hash[i] == h) || (g_skb_warm && g_skb_warm->hash[i] == h))
            return true;
    }
    return false;
}

void detour_sk_sort(SkList* g, SkList* gp, SkList* p, SkList* o, uint64_t tex, uint64_t model, uintptr_t* out)
{
    if (!t_sk_rebuilding && model == kLuciaModelHash && out) {
        const uintptr_t new_app = reinterpret_cast<uintptr_t>(out) - 0x220;
        const uintptr_t prev_app = g_lucia_last_app.exchange(new_app, std::memory_order_release);
        g_lucia_last_tex.store(tex, std::memory_order_relaxed);
        if (new_app != prev_app) {
            // New Lucia ped / Mirror preview clone / cutscene clone spawned -> capture its 3D head mesh once!
            g_ped_reloaded.store(true, std::memory_order_relaxed);
        }
    }
    if (model == kLuciaModelHash && p && o && p->data && o->data) {
        const int tone = g_want_skin_tone.load(std::memory_order_relaxed);
        const int warm = g_want_skin_warm.load(std::memory_order_relaxed);
        if (tone != 0 || warm != 0)
            sk_ensure_registered();
        if ((tone != 0 && g_skb_mel && g_skb_mel->placed) || (warm != 0 && g_skb_warm && g_skb_warm->placed)) {
            uint32_t add_h[kSkZones * 2]{};
            uint32_t add_o[kSkZones * 2]{};
            uint32_t k = 0;
            for (int z = 0; z < kSkZones; ++z) {
                if (!(kSkZMask & (1 << z))) continue;
                if (tone != 0 && g_skb_mel && g_skb_mel->placed) {
                    add_h[k] = g_skb_mel->hash[z * kSkKinds + (tone < 0 ? 1 : 0)];
                    add_o[k] = static_cast<uint32_t>(std::abs(tone));
                    ++k;
                }
                if (warm != 0 && g_skb_warm && g_skb_warm->placed) {
                    add_h[k] = g_skb_warm->hash[z * kSkKinds + (warm < 0 ? 1 : 0)];
                    add_o[k] = static_cast<uint32_t>(std::abs(warm));
                    ++k;
                }
            }
            const uint32_t n0 = p->count;
            const uint32_t cap = std::min(p->cap, o->cap);
            if (k > 0 && n0 + k <= cap) {
                if (o->count != n0) {
                    for (uint32_t i = 0; i < n0; ++i) o->data[i] = 100;
                    o->count = n0;
                }
                if (n0 > 0) {
                    std::memmove(p->data + k, p->data, size_t(n0) * 4);
                    std::memmove(o->data + k, o->data, size_t(n0) * 4);
                }
                for (uint32_t i = 0; i < k; ++i) {
                    p->data[i] = add_h[i];
                    o->data[i] = add_o[i];
                }
                p->count = n0 + k;
                o->count = n0 + k;
            }
        }
    }
    g_orig_sk_sort(g, gp, p, o, tex, model, out);
}

uintptr_t get_player_ped_ptr()
{
    uintptr_t p = 0;
    if (g_game_base) rd_mem(g_game_base + kRvaPlayerPed, p);
    return p;
}

uint64_t get_ped_model_hash(uintptr_t ent)
{
    uintptr_t arch = 0;
    uint64_t m = 0;
    return (ent > 0x10000 && rd_mem(ent + 0x20, arch) && arch > 0x10000 && rd_mem(arch + 0x60, m)) ? m : 0;
}

struct RawPedPool {
    uintptr_t storage;
    uint32_t stride;
    uint32_t capacity;
    uint32_t used;
    uint32_t reserved;
    uintptr_t pages;
    uint64_t free_head;
    uintptr_t slots;
    uint32_t mask;
    uint32_t padding;
};

std::vector<uintptr_t> g_cached_lucia_peds;
uint64_t g_ped_cache_ms = 0;

// Collect ALL live Lucia ped entities (normal player ped AND Mirror/Salon preview clone ped!)
// Cached for 1.5s so slider drags incur ZERO ped-pool scans / zero stutter!
const std::vector<uintptr_t>& get_lucia_peds_cached(bool force_refresh = false)
{
    const uint64_t now = GetTickCount64();
    const uintptr_t cur_player = get_player_ped_ptr();
    const bool player_changed = (cur_player > 0x10000 && get_ped_model_hash(cur_player) == kLuciaModelHash &&
                                 (g_cached_lucia_peds.empty() || g_cached_lucia_peds[0] != cur_player));
    if (!force_refresh && !player_changed && !g_cached_lucia_peds.empty() && (now - g_ped_cache_ms) < 1500ull)
        return g_cached_lucia_peds;
    g_ped_cache_ms = now;
    g_cached_lucia_peds.clear();
    auto push_unique = [&](uintptr_t p) {
        if (p < 0x10000 || get_ped_model_hash(p) != kLuciaModelHash) return;
        for (uintptr_t ex : g_cached_lucia_peds) if (ex == p) return;
        g_cached_lucia_peds.push_back(p);
    };
    push_unique(get_player_ped_ptr());
    if (!g_game_base) return g_cached_lucia_peds;
    uintptr_t pp = 0;
    RawPedPool raw{};
    if (!rd_mem(g_game_base + kRvaPedPool, pp) || pp < 0x10000 || !safe_read(pp, &raw, sizeof(raw)) ||
        raw.storage < 0x10000 || raw.slots < 0x10000 || raw.stride < 0x40 || raw.stride > 0x4000 ||
        !raw.capacity || raw.capacity > 16384 || !raw.mask)
        return g_cached_lucia_peds;
    static std::vector<uint32_t> states;
    states.resize(raw.capacity);
    if (!safe_read(raw.slots, states.data(), states.size() * 4))
        return g_cached_lucia_peds;
    for (size_t i = 0; i < states.size(); ++i) {
        if ((states[i] & raw.mask) != raw.mask) continue;
        const uintptr_t p = raw.storage + i * raw.stride;
        push_unique(p);
        if (g_cached_lucia_peds.size() >= 8) break;
    }
    return g_cached_lucia_peds;
}

bool sk_ped_has_our_skin(uintptr_t ent)
{
    uintptr_t h = 0, app = 0, s0 = 0;
    if (!rd_mem(ent + 0x28, h) || h < 0x10000 || !rd_mem(h + 0x150, app) || app < 0x10000) return false;
    if (!rd_mem(app + 0x220, s0) || s0 < 0x10000) return false;
    int32_t cnt = 0;
    if (!rd_mem(s0 + 0x1D0, cnt) || cnt <= 0 || cnt > 29) return false;
    for (int i = 0; i < cnt; ++i) {
        uintptr_t prec = 0;
        uint32_t ph = 0;
        if (rd_mem(s0 + size_t(i) * 16, prec) && prec > 0x10000 && rd_mem(prec + 0x48, ph) && sk_is_our_hash(ph))
            return true;
    }
    return false;
}

bool sk_rebuild_one_ped(uintptr_t ent, bool force_log = false)
{
    uintptr_t h = 0, app = 0;
    if (!rd_mem(ent + 0x28, h) || h < 0x10000 || !rd_mem(h + 0x150, app) || app < 0x10000) return false;
    uint8_t st = 0;
    if (!rd_mem(app + 0x3A2, st) || !(st & 2)) {
        if (force_log) logf("skin_rebuild: ped=0x%016llX app not ready (st=0x%02X)", static_cast<unsigned long long>(ent), st);
        return false;
    }

    uintptr_t stacks[kSkZones]{};
    if (!safe_read(app + 0x220, stacks, sizeof(stacks))) return false;

    static uint32_t pre[170], op[170], grp[4], gp[4];
    uint32_t n = 0;
    for (int z = 0; z < kSkZones; ++z) {
        const uintptr_t s = stacks[z];
        if (!s || s < 0x10000) continue;
        int32_t cnt = 0;
        if (!rd_mem(s + 0x1D0, cnt) || cnt < 0 || cnt > 29) return false;
        for (int i = 0; i < cnt; ++i) {
            uintptr_t prec = 0;
            float ov = 0.f;
            uint32_t ph = 0;
            if (!rd_mem(s + size_t(i) * 16, prec) || !rd_mem(s + size_t(i) * 16 + 8, ov) ||
                prec < 0x10000 || !rd_mem(prec + 0x48, ph) || !std::isfinite(ov))
                return false;
            if (sk_is_our_hash(ph)) continue;
            if (n >= 150) return false;
            pre[n] = ph;
            op[n] = static_cast<uint32_t>(std::lround(std::clamp(ov, 0.f, 1.f) * 100.f));
            ++n;
        }
    }

    uint64_t tex = reinterpret_cast<uint64_t>(&g_sk_notex);
    if (n > 0) {
        uint32_t want_n = 0;
        if (!rd_mem(app + 0x2BC, want_n) || want_n > 4096) return false;
        auto tex_ok = [&](uint64_t t) -> bool {
            uint32_t tn = 0; uintptr_t d = 0;
            return t > 0x10000 && rd_mem(t + 4, tn) && tn == want_n && rd_mem(t + 8, d) && (!tn || is_readable_mem(d, size_t(tn) * 4));
        };
        uintptr_t c[3]{};
        if (safe_read((app + 0x317) & ~uintptr_t(0xF), c, sizeof(c)) && c[0] == app && c[1] == ent && c[2] > 0x10000 && tex_ok(c[2] + 0x240))
            tex = c[2] + 0x240;
        else if (safe_read((h + 0x9E7) & ~uintptr_t(0xF), c, sizeof(c)) && c[0] == h && c[1] == ent && c[2] > 0x10000 && tex_ok(c[2] + 0x240))
            tex = c[2] + 0x240;
        else if (g_lucia_last_app.load(std::memory_order_acquire) == app && tex_ok(g_lucia_last_tex.load(std::memory_order_relaxed)))
            tex = g_lucia_last_tex.load(std::memory_order_relaxed);
        else {
            static int notex_cnt = 0;
            if (notex_cnt++ < 5)
                logf("skin_rebuild: tex_of not found (ent=0x%016llX n=%u want_n=%u)",
                     static_cast<unsigned long long>(ent), n, want_n);
            return false;
        }
    }

    SkList P{170, n, pre}, O{170, n, op}, G{4, 0, grp}, GP{4, 0, gp};
    uintptr_t out[kSkZones]{};
    t_sk_rebuilding = true;
    detour_sk_sort(&G, &GP, &P, &O, tex, kLuciaModelHash, out);
    t_sk_rebuilding = false;

    uintptr_t now_app = 0;
    if (!rd_mem(h + 0x150, now_app) || now_app != app) return false;
    int swapped = 0;
    for (int z = 0; z < kSkZones; ++z) {
        if (!(kSkZMask & (1 << z))) continue;
        auto* slot = reinterpret_cast<void* volatile*>(app + 0x220 + size_t(z) * 8);
        if (InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(out[z]), reinterpret_cast<void*>(stacks[z])) == reinterpret_cast<void*>(stacks[z]))
            ++swapped;
    }
    static int swap_log_cnt = 0;
    if (swapped > 0 && (force_log || swap_log_cnt++ < 16))
        logf("skin_rebuild: ped=0x%016llX swapped %d zones (tone=%d warm=%d n=%u)",
             static_cast<unsigned long long>(ent), swapped, g_want_skin_tone.load(), g_want_skin_warm.load(), n);
    else if (swapped == 0 && force_log)
        logf("skin_rebuild: ped=0x%016llX swapped 0 zones (tone=%d warm=%d n=%u)",
             static_cast<unsigned long long>(ent), g_want_skin_tone.load(), g_want_skin_warm.load(), n);
    return swapped > 0;
}

int sk_rebuild_lucia_on_script_thread(bool force_refresh_peds = false, bool force_log = false)
{
    if (!g_orig_sk_sort) return 0;
    const bool want_skin = (g_want_skin_tone.load(std::memory_order_relaxed) != 0 ||
                            g_want_skin_warm.load(std::memory_order_relaxed) != 0);
    if (want_skin || g_skb_mel || g_skb_warm) {
        if (!sk_ensure_registered() && want_skin) return 0;
    }

    const auto& peds = get_lucia_peds_cached(force_refresh_peds);
    int ok = 0;
    for (uintptr_t ent : peds) {
        if (sk_rebuild_one_ped(ent, force_log)) ++ok;
    }
    return ok;
}

// ---- Real-Time 3D Eyebrow Strand Color (pure data, zero hooks) ---------------------------------

struct HcMap { uint32_t rva, node, next, rec; };
constexpr HcMap kHcRampMap{kRvaHcRamps, 0x110, 0x100, 0x10};
constexpr HcMap kHcSetMap{kRvaHcSets, 0x28, 0x20, 0x04};

bool g_brow_ready = false;
uint8_t g_hc_curve[0x50]{};
uint32_t g_brow_hashes[5]{}; // 4 ramps + 1 set
uint32_t g_brow_orig_set = 0;
std::atomic<bool> g_brow_dirty{false};
std::atomic<float> g_want_brow_hue{0.f};
std::atomic<float> g_want_brow_light{0.f};

int hc_find_node(const HcMap& m, uint32_t key, uintptr_t& out_node, uintptr_t* out_slot = nullptr)
{
    out_node = 0;
    uintptr_t b = 0; uint32_t n = 0;
    if (!key || !g_game_base || !rd_mem(g_game_base + m.rva, b) || !rd_mem(g_game_base + m.rva + 8, n) ||
        b < 0x10000 || (b & 7) || n < 16 || n > 0x100000)
        return -1;
    const uintptr_t slot = b + size_t(key % n) * 8;
    if (out_slot) *out_slot = slot;
    uintptr_t p = 0;
    if (!rd_mem(slot, p)) return -1;
    for (int guard = 0; p && guard < 10000; ++guard) {
        uint32_t k = 0;
        if (p < 0x10000 || (p & 7) || !rd_mem(p, k)) return -1;
        if (k == key) { out_node = p; return 1; }
        if (!rd_mem(p + m.next, p)) return -1;
    }
    return 0;
}

uint32_t pack_rgba(float r, float g, float b)
{
    auto ch = [](float x) -> uint32_t {
        return static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(std::clamp(x, 0.f, 1.f) * 255.f)), 0, 255));
    };
    return ch(r) | (ch(g) << 8) | (ch(b) << 16) | 0xFF000000u;
}

void hsl_to_rgb(float h_deg, float s, float l, float rgb[3])
{
    const float h = std::fmod(std::fmod(h_deg, 360.f) + 360.f, 360.f) / 60.f;
    const float c = (1.f - std::fabs(2.f * l - 1.f)) * s;
    const float x = c * (1.f - std::fabs(std::fmod(h, 2.f) - 1.f));
    const float m = l - c * 0.5f;
    float r = 0, g = 0, b = 0;
    if (h < 1) { r = c; g = x; }
    else if (h < 2) { r = x; g = c; }
    else if (h < 3) { g = c; b = x; }
    else if (h < 4) { g = x; b = c; }
    else if (h < 5) { r = x; b = c; }
    else { r = c; b = x; }
    rgb[0] = std::clamp(r + m, 0.02f, 0.96f);
    rgb[1] = std::clamp(g + m, 0.02f, 0.96f);
    rgb[2] = std::clamp(b + m, 0.02f, 0.96f);
}

bool brow_init_tables()
{
    uintptr_t dummy = 0;
    if (g_brow_ready && hc_find_node(kHcSetMap, g_brow_hashes[4], dummy) == 1)
        return true;
    g_brow_ready = false;
    uintptr_t stock = 0;
    if (hc_find_node(kHcRampMap, kHcStockRamp, stock) != 1) return false;
    if (!safe_read(stock + kHcRampMap.rec + 0x50, g_hc_curve, sizeof(g_hc_curve))) return false;

    const char* names[5] = {"lfs_brow_r0", "lfs_brow_r1", "lfs_brow_r2", "lfs_brow_r3", "lfs_brow_set"};
    for (int i = 0; i < 5; ++i) g_brow_hashes[i] = joaat32(names[i]);

    auto g_alloc = reinterpret_cast<GameAlloc16Fn>(g_game_base + kRvaGameAlloc16);
    auto enter = [&](const HcMap& m, const uint8_t* img) -> bool {
        uint32_t key = 0; std::memcpy(&key, img, 4);
        uintptr_t ex = 0, slot = 0;
        const int f = hc_find_node(m, key, ex, &slot);
        if (f == 1) return true;
        if (f < 0 || !slot) return false;
        const uintptr_t node = g_alloc(m.node);
        if (!node || (node & 15)) return false;
        uintptr_t head = 0;
        if (!rd_mem(slot, head)) return false;
        if (!safe_write(node, img, m.node) || !safe_write(node + m.next, &head, 8)) return false;
        MemoryBarrier();
        InterlockedExchangePointer(reinterpret_cast<void* volatile*>(slot), reinterpret_cast<void*>(node));
        return true;
    };

    for (int r = 0; r < 4; ++r) {
        alignas(16) uint8_t img[0x110]{};
        std::memcpy(img, &g_brow_hashes[r], 4);
        std::memcpy(img + kHcRampMap.rec, &g_brow_hashes[r], 4);
        std::memcpy(img + kHcRampMap.rec + 0x50, g_hc_curve, sizeof(g_hc_curve));
        if (!enter(kHcRampMap, img)) return false;
    }
    uint8_t simg[0x28]{};
    std::memcpy(simg, &g_brow_hashes[4], 4);
    std::memcpy(simg + 4, &g_brow_hashes[4], 4);
    for (int r = 0; r < 4; ++r) std::memcpy(simg + 8 + size_t(r) * 4, &g_brow_hashes[r], 4);
    if (!enter(kHcSetMap, simg)) return false;

    g_brow_ready = true;
    logf("Eyebrow strand color tables ready (set=0x%08X)", g_brow_hashes[4]);
    return true;
}

void brow_update_on_script_thread(bool player_only = false, bool force_refresh_peds = false)
{
    std::vector<uintptr_t> single;
    const std::vector<uintptr_t>* peds_ptr = nullptr;
    if (player_only) {
        const uintptr_t p = get_player_ped_ptr();
        if (p && get_ped_model_hash(p) == kLuciaModelHash) single.push_back(p);
        peds_ptr = &single;
    } else {
        peds_ptr = &get_lucia_peds_cached(force_refresh_peds);
    }
    const auto& peds = *peds_ptr;
    if (peds.empty()) return;

    const float hue = g_want_brow_hue.load(std::memory_order_relaxed);
    const float light_val = g_want_brow_light.load(std::memory_order_relaxed);
    const bool enabled = (hue >= 0.5f || std::fabs(light_val) >= 0.005f);
    if (enabled && !brow_init_tables()) return;

    if (enabled) {
        const float eff_hue = (hue >= 0.5f) ? hue : 28.0f; // Natural warm dark-brown base when hue=Orig
        const float sat     = (hue >= 0.5f) ? 0.55f : 0.22f;
        const float light   = std::clamp(0.24f + light_val * 0.92f, 0.03f, 0.86f);
        float base_rgb[3]{};
        hsl_to_rgb(eff_hue, sat, light, base_rgb);
        const uint32_t avg = pack_rgba(base_rgb[0], base_rgb[1], base_rgb[2]);
        uint32_t px[16]{};
        for (int j = 0; j < 16; ++j) {
            const float mul = 0.78f + 0.35f * (j / 15.f);
            px[j] = pack_rgba(base_rgb[0] * mul, base_rgb[1] * mul, base_rgb[2] * mul);
        }
        float stops[4][4]{};
        for (int s = 0; s < 4; ++s) {
            const float mul = 0.80f + 0.30f * (s / 3.f);
            stops[s][0] = std::clamp(base_rgb[0] * mul, 0.f, 1.f);
            stops[s][1] = std::clamp(base_rgb[1] * mul, 0.f, 1.f);
            stops[s][2] = std::clamp(base_rgb[2] * mul, 0.f, 1.f);
        }
        for (int r = 0; r < 4; ++r) {
            uintptr_t node = 0;
            if (hc_find_node(kHcRampMap, g_brow_hashes[r], node) == 1) {
                const uintptr_t at = node + kHcRampMap.rec;
                safe_write(at + 0x10, stops, sizeof(stops));
                safe_write(at + 0xA0, &avg, 4);
                safe_write(at + 0xA4, px, sizeof(px));
            }
        }
        uintptr_t snode = 0;
        if (hc_find_node(kHcSetMap, g_brow_hashes[4], snode) == 1)
            safe_write(snode + kHcSetMap.rec + 0x14, &avg, 4);
    }

    uintptr_t gen = 0, ptrs = 0;
    if (!rd_mem(g_game_base + kRvaHcInstGen, gen) || !rd_mem(g_game_base + kRvaHcInstPtr, ptrs) ||
        gen < 0x10000 || ptrs < 0x10000) return;

    static int brow_log_cnt = 0;
    int brow_hits = 0;
    for (uintptr_t ent : peds) {
        uintptr_t h = 0, app = 0, pieces = 0, lists = 0;
        uint32_t n = 0, bits[7]{};
        if (!rd_mem(ent + 0x28, h) || h < 0x10000 || !rd_mem(h + 0x150, app) || app < 0x10000) continue;
        if (!rd_mem(app + 0x1C, n) || n > 224 || !rd_mem(app + 0x20, pieces) ||
            !rd_mem(app + 0xE0, lists) || !safe_read(app + 0x384, bits, sizeof(bits))) continue;
        if (pieces < 0x10000 || lists < 0x10000) continue;

        for (uint32_t i = 0; i < n; ++i) {
            if (!((bits[i >> 5] >> (i & 31)) & 1)) continue;
            uint32_t place = 0;
            if (!rd_mem(pieces + size_t(i) * 0x110 + 0x1C, place)) continue;
            struct { uintptr_t p; uint16_t cnt; } L{};
            if (!safe_read(lists + size_t(i) * 0x10, &L, 10) || !L.cnt || L.cnt > 64 || L.p < 0x10000) continue;
            // Match all eyebrow strand slots: makeup brows (0x0242A48F), story brows (0x7C50AD43),
            // brow color (0xBC5D1108 / 0x670E0AE9), generic brows (0xC9469A2B)
            const bool is_brow = (place == 0x0242A48Fu || place == 0x7C50AD43u || place == kPlaceEyebrows ||
                                  place == 0x670E0AE9u || place == 0xBC5D1108u);
            if (!is_brow) continue;
            uint32_t hs[64]{};
            if (!safe_read(L.p, hs, size_t(L.cnt) * 4)) continue;
            for (uint16_t k = 0; k < L.cnt; ++k) {
                const uint32_t handle = hs[k];
                if (handle == 0xFFFFFFFFu) continue;
                const size_t idx = handle & 0xFFFFu;
                uint32_t gval = 0; uintptr_t inst = 0;
                if (!rd_mem(gen + idx * 4, gval) || ((gval ^ handle) & 0xFF0000u) ||
                    !rd_mem(ptrs + idx * 8, inst) || inst < 0x10000 || (inst & 7)) continue;
                uint32_t cur_set = 0;
                if (!rd_mem(inst + 0x1F0, cur_set)) continue;
                if (cur_set && cur_set != g_brow_hashes[4]) g_brow_orig_set = cur_set;
                const uint32_t want_set = enabled ? g_brow_hashes[4] : g_brow_orig_set;
                if (want_set && cur_set != want_set) {
                    safe_write(inst + 0x1F0, &want_set, 4);
                    ++brow_hits;
                }
            }
        }
    }
    if (brow_hits > 0 && brow_log_cnt++ < 10)
        logf("Updated %d eyebrow strand instance(s) across %zu Lucia ped(s) -> set 0x%08X",
             brow_hits, peds.size(), enabled ? g_brow_hashes[4] : g_brow_orig_set);
}

std::atomic<bool> g_panel_open{false};
uint64_t g_last_skin_apply_ms = 0;
uint64_t g_last_skin_tick_ms = 0;
uintptr_t g_last_synced_player_app = 0;
uintptr_t g_last_head_ped_app = 0;

void detour_frame_count(NativeCallContext* c)
{
    g_orig_frame_cnt(c);
    const bool did_brow_dress = mirror_unlock::on_script_frame();
    const uint64_t now = GetTickCount64();
    // 1. Live slider drag / Restore / Reset updates
    //    Never collide skin_rebuild with APPLY_INVENTORY_ITEM_TO_PED on the exact same frame!
    if (!did_brow_dress && g_skin_dirty.load(std::memory_order_relaxed) && (now - g_last_skin_apply_ms) >= 65ull) {
        const bool force_ref = g_skin_force_refresh.exchange(false, std::memory_order_relaxed);
        g_skin_dirty.store(false, std::memory_order_relaxed);
        g_last_skin_apply_ms = now;
        if (force_ref) g_last_synced_player_app = 0;
        const int swapped = sk_rebuild_lucia_on_script_thread(force_ref, force_ref);
        if (swapped == 0) {
            const int rem = g_skin_retry_left.load(std::memory_order_relaxed);
            if (rem > 0) {
                g_skin_retry_left.store(rem - 1, std::memory_order_relaxed);
                g_skin_force_refresh.store(true, std::memory_order_relaxed);
                g_skin_dirty.store(true, std::memory_order_relaxed);
            }
        } else {
            g_skin_retry_left.store(0, std::memory_order_relaxed);
        }
    }
    if (g_brow_dirty.exchange(false, std::memory_order_relaxed)) {
        const bool force_ref = g_brow_force_refresh.exchange(false, std::memory_order_relaxed);
        brow_update_on_script_thread(false, force_ref);
    }
    // 2. Ultra-lightweight background check (every 2s): NEVER scans ped pool or rebuilds skin
    //    unless Lucia's appearance object actually changed or skin state drifted.
    //    During normal gameplay this does ~3 pointer reads (< 0.001 ms) = ZERO stutter!
    if (now - g_last_skin_tick_ms >= 2000ull) {
        g_last_skin_tick_ms = now;
        const bool want_skin = (g_want_skin_tone.load(std::memory_order_relaxed) != 0 ||
                                g_want_skin_warm.load(std::memory_order_relaxed) != 0);
        const bool want_brow = (g_want_brow_hue.load(std::memory_order_relaxed) >= 0.5f ||
                                std::fabs(g_want_brow_light.load(std::memory_order_relaxed)) >= 0.005f);

        if (g_panel_open.load(std::memory_order_relaxed)) {
            // UI is open (e.g. inside Mirror): refresh clone cache lazily
            if (want_skin || want_brow) {
                get_lucia_peds_cached(true);
                if (want_brow) brow_update_on_script_thread(false);
            }
            return;
        }
        // Normal gameplay (UI closed): NO ped-pool scan, NO periodic skin GPU rebuild unless needed!
        const uintptr_t ent = get_player_ped_ptr();
        if (ent && get_ped_model_hash(ent) == kLuciaModelHash) {
            uintptr_t h = 0, app = 0;
            if (rd_mem(ent + 0x28, h) && h > 0x10000 && rd_mem(h + 0x150, app) && app > 0x10000) {
                const bool has_our = (g_skb_mel || g_skb_warm) ? sk_ped_has_our_skin(ent) : false;
                const uintptr_t prev_app = g_last_synced_player_app;
                const bool app_changed = (app != prev_app);
                if (app_changed) g_last_synced_player_app = app;
                if (app != g_last_head_ped_app) {
                    g_last_head_ped_app = app;
                    g_ped_reloaded.store(true, std::memory_order_relaxed);
                }
                if ((want_skin && (app_changed || !has_our)) || (!want_skin && has_our)) {
                    if (want_skin && !sk_ensure_registered()) {
                        g_last_synced_player_app = 0;
                    } else if (!sk_rebuild_one_ped(ent, false)) {
                        g_last_synced_player_app = 0;
                    }
                }
            }
            if (want_brow) brow_update_on_script_thread(true);
        }
    }
}

// ---- Multi-Layer Input Blocker (XInput + XInputEx + RawInput HID + GTA VI PAD natives) ---------

using XInputGetStateFn = DWORD (WINAPI*)(DWORD, XINPUT_STATE*);
using GetRawInputDataFn = UINT (WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);

XInputGetStateFn  g_orig_xinput14   = nullptr;
XInputGetStateFn  g_orig_xinput14ex = nullptr;
XInputGetStateFn  g_orig_xinput13   = nullptr;
XInputGetStateFn  g_orig_xinput910  = nullptr;
GetRawInputDataFn g_orig_raw_input  = nullptr;

NativeHandler g_orig_pad_pressed       = nullptr;
NativeHandler g_orig_pad_just_pressed  = nullptr;
NativeHandler g_orig_pad_just_released = nullptr;
NativeHandler g_orig_pad_normal        = nullptr;
NativeHandler g_orig_pad_value         = nullptr;

std::atomic<uint64_t> g_suppress_game_until_ms{0};
std::atomic<bool>     g_rs_active{false};

void sanitize_for_game(XINPUT_STATE* st)
{
    if (!st) return;
    st->Gamepad.wButtons = 0;
    st->Gamepad.bLeftTrigger = 0;
    st->Gamepad.bRightTrigger = 0;
    st->Gamepad.sThumbLX = 0;
    st->Gamepad.sThumbLY = 0;
}

bool should_block_game_pad()
{
    return g_panel_open.load(std::memory_order_relaxed) ||
           GetTickCount64() < g_suppress_game_until_ms.load(std::memory_order_relaxed);
}

DWORD WINAPI detour_xinput14(DWORD idx, XINPUT_STATE* st)
{
    const DWORD r = g_orig_xinput14(idx, st);
    if (r == ERROR_SUCCESS && should_block_game_pad())
        sanitize_for_game(st);
    return r;
}

DWORD WINAPI detour_xinput14ex(DWORD idx, XINPUT_STATE* st)
{
    const DWORD r = g_orig_xinput14ex(idx, st);
    if (r == ERROR_SUCCESS && should_block_game_pad())
        sanitize_for_game(st);
    return r;
}

DWORD WINAPI detour_xinput13(DWORD idx, XINPUT_STATE* st)
{
    const DWORD r = g_orig_xinput13(idx, st);
    if (r == ERROR_SUCCESS && should_block_game_pad())
        sanitize_for_game(st);
    return r;
}

DWORD WINAPI detour_xinput910(DWORD idx, XINPUT_STATE* st)
{
    const DWORD r = g_orig_xinput910(idx, st);
    if (r == ERROR_SUCCESS && should_block_game_pad())
        sanitize_for_game(st);
    return r;
}

UINT WINAPI detour_raw_input(HRAWINPUT hRawInput, UINT uiCommand, LPVOID pData, PUINT pcbSize, UINT cbSizeHeader)
{
    const UINT r = g_orig_raw_input(hRawInput, uiCommand, pData, pcbSize, cbSizeHeader);
    if (r != static_cast<UINT>(-1) && pData && uiCommand == RID_INPUT && should_block_game_pad()) {
        auto* raw = reinterpret_cast<RAWINPUT*>(pData);
        if (raw->header.dwType == RIM_TYPEHID) {
            return 0;
        }
    }
    return r;
}

void detour_pad_bool(NativeCallContext* c, NativeHandler orig)
{
    if (should_block_game_pad()) {
        if (c && c->result) c->result[0] = 0;
        return;
    }
    orig(c);
}

void detour_pad_pressed(NativeCallContext* c)       { detour_pad_bool(c, g_orig_pad_pressed); }
void detour_pad_just_pressed(NativeCallContext* c)  { detour_pad_bool(c, g_orig_pad_just_pressed); }
void detour_pad_just_released(NativeCallContext* c) { detour_pad_bool(c, g_orig_pad_just_released); }

void detour_pad_normal(NativeCallContext* c)
{
    if (should_block_game_pad() && !g_rs_active.load(std::memory_order_relaxed)) {
        if (c && c->result) c->result[0] = 0; // 0.0f
        return;
    }
    g_orig_pad_normal(c);
}

void detour_pad_value(NativeCallContext* c)
{
    if (should_block_game_pad() && !g_rs_active.load(std::memory_order_relaxed)) {
        if (c && c->result) c->result[0] = 127; // neutral axis
        return;
    }
    g_orig_pad_value(c);
}

DWORD read_raw_xinput(XINPUT_STATE* st)
{
    if (g_orig_xinput14) return g_orig_xinput14(0, st);
    if (g_orig_xinput14ex) return g_orig_xinput14ex(0, st);
    if (g_orig_xinput13) return g_orig_xinput13(0, st);
    if (g_orig_xinput910) return g_orig_xinput910(0, st);
    return ERROR_DEVICE_NOT_CONNECTED;
}

void install_xinput_hooks()
{
    MH_STATUS init_st = MH_Initialize();
    if (init_st != MH_OK && init_st != MH_ERROR_ALREADY_INITIALIZED) {
        logf("WARN: MH_Initialize failed (%s)", MH_StatusToString(init_st));
        return;
    }

    auto hook_proc = [](HMODULE m, const char* name_or_ord, const char* log_name, void* detour, void** orig) {
        if (!m) return;
        FARPROC fp = GetProcAddress(m, name_or_ord);
        if (!fp) return;
        void* tr = nullptr;
        MH_STATUS st = MH_CreateHook(reinterpret_cast<void*>(fp), detour, &tr);
        if (st == MH_OK) st = MH_EnableHook(reinterpret_cast<void*>(fp));
        if (st == MH_OK && tr) {
            *orig = tr;
            logf("Hooked %s", log_name);
        }
    };

    HMODULE x14 = GetModuleHandleW(L"xinput1_4.dll");
    if (!x14) x14 = LoadLibraryW(L"xinput1_4.dll");
    hook_proc(x14, "XInputGetState", "xinput1_4!XInputGetState",
              reinterpret_cast<void*>(&detour_xinput14), reinterpret_cast<void**>(&g_orig_xinput14));
    hook_proc(x14, MAKEINTRESOURCEA(100), "xinput1_4!XInputGetStateEx(#100)",
              reinterpret_cast<void*>(&detour_xinput14ex), reinterpret_cast<void**>(&g_orig_xinput14ex));

    hook_proc(GetModuleHandleW(L"xinput1_3.dll"), "XInputGetState", "xinput1_3!XInputGetState",
              reinterpret_cast<void*>(&detour_xinput13), reinterpret_cast<void**>(&g_orig_xinput13));
    hook_proc(GetModuleHandleW(L"xinput9_1_0.dll"), "XInputGetState", "xinput9_1_0!XInputGetState",
              reinterpret_cast<void*>(&detour_xinput910), reinterpret_cast<void**>(&g_orig_xinput910));

    hook_proc(GetModuleHandleW(L"user32.dll"), "GetRawInputData", "user32!GetRawInputData",
              reinterpret_cast<void*>(&detour_raw_input), reinterpret_cast<void**>(&g_orig_raw_input));
}

void install_pad_native_hooks(uintptr_t base)
{
    auto hook_rva = [&](uint32_t rva, const char* name, void* detour, NativeHandler* orig) {
        void* target = reinterpret_cast<void*>(base + rva);
        void* tr = nullptr;
        MH_STATUS st = MH_CreateHook(target, detour, &tr);
        if (st == MH_OK) st = MH_EnableHook(target);
        if (st == MH_OK && tr) {
            *orig = reinterpret_cast<NativeHandler>(tr);
            logf("Hooked %s (0x%08X)", name, rva);
        }
    };
    hook_rva(kRvaPadIsPressed,        "PAD::IS_CONTROL_PRESSED",       reinterpret_cast<void*>(&detour_pad_pressed),       &g_orig_pad_pressed);
    hook_rva(kRvaPadIsJustPressed,    "PAD::IS_CONTROL_JUST_PRESSED",  reinterpret_cast<void*>(&detour_pad_just_pressed),  &g_orig_pad_just_pressed);
    hook_rva(kRvaPadIsJustReleased,   "PAD::IS_CONTROL_JUST_RELEASED", reinterpret_cast<void*>(&detour_pad_just_released), &g_orig_pad_just_released);
    hook_rva(kRvaPadGetControlNormal, "PAD::GET_CONTROL_NORMAL",       reinterpret_cast<void*>(&detour_pad_normal),        &g_orig_pad_normal);
    hook_rva(kRvaPadGetControlValue,  "PAD::GET_CONTROL_VALUE",        reinterpret_cast<void*>(&detour_pad_value),         &g_orig_pad_value);
    hook_rva(kRvaGetFrameCount,       "MISC::GET_FRAME_COUNT",         reinterpret_cast<void*>(&detour_frame_count),       &g_orig_frame_cnt);

    void* sk_target = reinterpret_cast<void*>(base + kRvaSkSort);
    void* sk_tr = nullptr;
    if (MH_CreateHook(sk_target, reinterpret_cast<void*>(&detour_sk_sort), &sk_tr) == MH_OK &&
        MH_EnableHook(sk_target) == MH_OK && sk_tr) {
        g_orig_sk_sort = reinterpret_cast<SkSortFn>(sk_tr);
        logf("Hooked skin_sort (0x%08X) for seamless whole-body skin tone", kRvaSkSort);
    }
}

// ---- Safe Memory Helpers -----------------------------------------------------------------------

bool safe_read(uintptr_t addr, void* dst, size_t n)
{
    if (addr < 0x10000 || n == 0) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(addr), dst, n, &got) && got == n;
}

bool safe_write(uintptr_t addr, const void* src, size_t n)
{
    if (addr < 0x10000 || n == 0) return false;
    SIZE_T put = 0;
    return WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(addr), src, n, &put) && put == n;
}

uintptr_t find_game_image()
{
    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t addr = 0x10000;
    constexpr uintptr_t max_addr = 0x00007FFFFFFFFFFFull;
    while (addr < max_addr && VirtualQuery(reinterpret_cast<void*>(addr), &mbi, sizeof(mbi))) {
        const uintptr_t next = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (mbi.State == MEM_COMMIT &&
            !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
            (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE)) &&
            mbi.RegionSize >= 0x1000) {
            uint8_t hdr[0x400]{};
            if (safe_read(reinterpret_cast<uintptr_t>(mbi.BaseAddress), hdr, sizeof(hdr))) {
                if (hdr[0] == 'M' && hdr[1] == 'Z') {
                    const uint32_t pe_off = *reinterpret_cast<const uint32_t*>(hdr + 0x3C);
                    if (pe_off >= 0x40 && pe_off + 0x100 <= sizeof(hdr) &&
                        std::memcmp(hdr + pe_off, "PE\0\0", 4) == 0) {
                        const uint32_t ts = *reinterpret_cast<const uint32_t*>(hdr + pe_off + 8);
                        const uint32_t img_size = *reinterpret_cast<const uint32_t*>(hdr + pe_off + 0x50);
                        if (ts == kTargetTimestamp && img_size == kTargetImageSize) {
                            const uintptr_t cand = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
                            MEMORY_BASIC_INFORMATION cmbi{};
                            if (VirtualQuery(reinterpret_cast<void*>(cand + kRvaProbeExec), &cmbi, sizeof(cmbi)) &&
                                cmbi.State == MEM_COMMIT &&
                                (cmbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                                                 PAGE_EXECUTE_WRITECOPY))) {
                                return cand;
                            }
                        }
                    }
                }
            }
        }
        if (next <= addr) break;
        addr = next;
    }
    return 0;
}

// ---- VODKA / Larp GPU Vertex Refresh -----------------------------------------------------------

namespace gpu_refresh {

using RefreshApi = uint32_t(__stdcall*)(size_t, size_t);
using ContractApi = uint32_t(__stdcall*)();
using FilledFn = void(__fastcall*)(const void*, uint64_t, uint64_t);
using NoteFn = void(__fastcall*)(const void*);
using PiecesFn = void(__fastcall*)(uintptr_t, size_t);

struct MlWindows {
    uint64_t cpu, size, gpu;
};

constexpr uint16_t any = 256;

static constexpr uint16_t kVertexCopy[] = {
    0x55, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8D, 0x6C, 0x24, 0x40, 0x48, 0xC7, 0x45, 0xF8,
    0xFE, 0xFF, 0xFF, 0xFF, 0x48, 0x89, 0xCF, 0x48, 0x8B, 0x05, any, any, any, any, 0xFF, 0xD0,
    0x48, 0x89, 0xC6, 0x48, 0x8B, 0x47, 0x20, 0x48, 0x85, 0xC0, 0x74, 0x22, 0x48, 0x8B, 0x40, 0x20,
    0x48, 0x85, 0xC0, 0x74, 0x19, 0x8B, 0x48, 0x08, 0x44, 0x0F, 0xB7, 0x40, 0x0C, 0x41, 0x81, 0xE0,
    0xFF, 0x0F, 0x00, 0x00, 0x4C, 0x0F, 0xAF, 0xC1, 0x48, 0x8B, 0x50, 0x18, 0xEB, 0x05, 0x45, 0x31,
    0xC0, 0x31, 0xD2, 0x48, 0x8B, 0x05, any, any, any, any, 0x48, 0x8B, 0x00, 0x48, 0x8B, 0x0D,
    any, any, any, any, 0x48, 0x8B, 0x09, 0x4C, 0x8B, 0x0D, any, any, any, any, 0x4D, 0x8B,
    0x09, 0x48, 0x89, 0x45, 0xE0, 0x48, 0x89, 0x4D, 0xE8, 0x4C, 0x89, 0x4D, 0xF0, 0x48, 0x8D, 0x4D,
    0xE0, 0xE8, any, any, any, any, 0x90, 0x48, 0x89, 0xF0, 0x48, 0x83, 0xC4, 0x40, 0x5F, 0x5E,
    0x5D, 0xC3
};
// LarpMoreBetter (LMB 0.7.0) vertex_copy callback variant (call rel32 at +0x80 -> rel at +0x81)
static constexpr uint16_t kVertexCopyLmb[] = {
    0x55, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8D, 0x6C, 0x24, 0x40, 0x48, 0xC7, 0x45, 0xF8,
    0xFE, 0xFF, 0xFF, 0xFF, 0x48, 0x89, 0xCF, 0x48, 0x8B, 0x05, any, any, any, any, 0xFF, 0xD0,
    0x48, 0x89, 0xC6, 0x48, 0x8B, 0x47, 0x20, 0x48, 0x85, 0xC0, 0x74, 0x22, 0x48, 0x8B, 0x40, 0x20,
    0x48, 0x85, 0xC0, 0x74, 0x19, 0x8B, 0x48, 0x08, 0x44, 0x0F, 0xB7, 0x40, 0x0C, 0x41, 0x81, 0xE0,
    0xFF, 0x0F, 0x00, 0x00, 0x4C, 0x0F, 0xAF, 0xC1, 0x48, 0x8B, 0x50, 0x18, 0xEB, 0x05, 0x45, 0x31,
    0xC0, 0x31, 0xD2, 0x48, 0x8B, 0x05, any, any, any, any, 0x48, 0x8B, 0x00, 0x48, 0x8B, 0x0D,
    any, any, any, any, 0x4C, 0x8B, 0x09, 0x48, 0x8B, 0x0D, any, any, any, any, 0x4C, 0x8B,
    0x11, 0x48, 0x8D, 0x4D, 0xE0, 0x48, 0x89, 0x01, 0x4C, 0x89, 0x49, 0x08, 0x4C, 0x89, 0x51, 0x10,
    0xE8, any, any, any, any, 0x90, 0x48, 0x89, 0xF0, 0x48, 0x83, 0xC4, 0x40, 0x5F, 0x5E, 0x5D,
    0xC3
};
static constexpr uint16_t kUpdate[] = {
    0x55, 0x56, 0x57, 0x48, 0x81, 0xEC, 0xC0, 0x00, 0x00, 0x00, 0x48, 0x8D, 0xAC, 0x24, 0x80, 0x00,
    0x00, 0x00, 0x48, 0xC7, 0x45, 0x38, 0xFE, 0xFF, 0xFF, 0xFF, 0x48, 0x85, 0xD2, 0x0F, 0x84, 0xB9,
    0x01, 0x00, 0x00, 0x4C, 0x89, 0xC6, 0x4D, 0x85, 0xC0, 0x0F, 0x84, 0xAD, 0x01, 0x00, 0x00, 0x48,
    0x89, 0xD7, 0xE8, any, any, any, any, 0x48, 0x8B, 0x05, any, any, any, any, 0x48, 0x85,
    0xC0, 0x0F, 0x84, 0x95, 0x01, 0x00, 0x00, 0xB1, 0x01, 0x31, 0xC0, 0xF0, 0x0F, 0xB0, 0x0D, any,
    any, any, any, 0x0F, 0x85, 0x29, 0x01, 0x00, 0x00
};
static constexpr uint16_t kUpdateWithRbx[] = {
    0x55, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xB8, 0x00, 0x00, 0x00, 0x48, 0x8D, 0xAC, 0x24, 0x80,
    0x00, 0x00, 0x00, 0x48, 0xC7, 0x45, 0x30, 0xFE, 0xFF, 0xFF, 0xFF, 0x48, 0x85, 0xD2, 0x0F, 0x84,
    0xD9, 0x01, 0x00, 0x00, 0x4C, 0x89, 0xC6, 0x4D, 0x85, 0xC0, 0x0F, 0x84, 0xCD, 0x01, 0x00, 0x00,
    0x48, 0x89, 0xD7, 0xE8, any, any, any, any, 0x48, 0x8B, 0x05, any, any, any, any, 0x48,
    0x85, 0xC0, 0x0F, 0x84, 0xB5, 0x01, 0x00, 0x00, 0xB1, 0x01, 0x31, 0xC0, 0xF0, 0x0F, 0xB0, 0x0D,
    any, any, any, any, 0x0F, 0x85, 0x49, 0x01, 0x00, 0x00
};
static constexpr uint16_t kUpdateWithR15[] = {
    0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x98,
    0x00, 0x00, 0x00, 0x48, 0x8D, 0xAC, 0x24, 0x80, 0x00, 0x00, 0x00, 0x48, 0xC7, 0x45, 0x10, 0xFE,
    0xFF, 0xFF, 0xFF, 0x48, 0x85, 0xD2, 0x0F, 0x84, 0x7F, 0x04, 0x00, 0x00, 0x4C, 0x89, 0xC6, 0x4D,
    0x85, 0xC0, 0x0F, 0x84, 0x73, 0x04, 0x00, 0x00, 0x49, 0x89, 0xD7, 0xE8, any, any, any, any,
    0x48, 0x8B, 0x05, any, any, any, any, 0x48, 0x85, 0xC0, 0x0F, 0x84, 0x5B, 0x04, 0x00, 0x00,
    0xB1, 0x01, 0x31, 0xC0, 0xF0, 0x0F, 0xB0, 0x0D, any, any, any, any, 0x0F, 0x85, 0xEC, 0x03,
    0x00, 0x00
};
static constexpr uint16_t kUpdateVodkaCur[] = {
    0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xB8,
    0x00, 0x00, 0x00, 0x48, 0x8D, 0xAC, 0x24, 0x80, 0x00, 0x00, 0x00, 0x48, 0xC7, 0x45, 0x30, 0xFE,
    0xFF, 0xFF, 0xFF, 0x48, 0x89, 0x55, 0x20, 0x48, 0x85, 0xD2, 0x0F, 0x84, any, any, 0x00, 0x00,
    0x4C, 0x89, 0xC6, 0x4D, 0x85, 0xC0, 0x0F, 0x84, any, any, 0x00, 0x00, 0xE8, any, any, any,
    any, 0x48, 0x8B, 0x05, any, any, any, any, 0x48, 0x85, 0xC0, 0x0F, 0x84, any, any, 0x00, 0x00
};
static constexpr uint16_t kSplitCopy[] = {
    0x55, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x48, 0x48, 0x8D, 0x6C, 0x24, 0x40, 0x48, 0xC7, 0x45,
    0x00, 0xFE, 0xFF, 0xFF, 0xFF, 0x48, 0x89, 0xCF, 0x48, 0x8B, 0x05, any, any, any, any, 0xFF,
    0xD0, 0x48, 0x89, 0xC6, 0x48, 0x8B, 0x47, 0x20, 0x48, 0x85, 0xC0, 0x74, 0x20, 0x48, 0x8B, 0x40,
    0x20, 0x48, 0x85, 0xC0, 0x74, 0x17, 0x8B, 0x48, 0x08, 0x0F, 0xB7, 0x78, 0x0C, 0x81, 0xE7, 0xFF,
    0x0F, 0x00, 0x00, 0x48, 0x0F, 0xAF, 0xF9, 0x48, 0x8B, 0x58, 0x18, 0xEB, 0x04, 0x31, 0xFF, 0x31,
    0xDB, 0x48, 0x8B, 0x05, any, any, any, any, 0x48, 0x8B, 0x00, 0x48, 0x8B, 0x0D, any, any,
    any, any, 0x48, 0x8B, 0x09, 0x48, 0x8B, 0x15, any, any, any, any, 0x48, 0x8B, 0x12, 0x48,
    0x89, 0x45, 0xE8, 0x48, 0x89, 0x4D, 0xF0, 0x48, 0x89, 0x55, 0xF8, 0x48, 0x85, 0xFF, 0x74, 0x1B,
    0x48, 0x85, 0xDB, 0x74, 0x16, 0x48, 0x8D, 0x4D, 0xE8, 0xE8, any, any, any, any, 0x90, 0x48,
    0x89, 0xD9, 0x48, 0x89, 0xFA, 0xE8, any, any, any, any, 0x90, 0x48, 0x89, 0xF0, 0x48, 0x83,
    0xC4, 0x48, 0x5B, 0x5F, 0x5E, 0x5D, 0xC3
};
static constexpr uint16_t kNoteWindows[] = {
    0x56, 0x48, 0x81, 0xEC, 0x10, 0x01, 0x00, 0x00, 0x4C, 0x8B, 0x05, any, any, any, any, 0x48,
    0x8B, 0x11, 0x48, 0x8B, 0x41, 0x08, 0x49, 0x39, 0xC0, 0x75, 0x1D, 0x4C, 0x8B, 0x05, any, any,
    any, any, 0x49, 0x39, 0xD0, 0x75, 0x11, 0x4C, 0x8B, 0x05, any, any, any, any, 0x4C, 0x3B,
    0x41, 0x10, 0x0F, 0x84, 0xB3, 0x01, 0x00, 0x00
};
static constexpr uint16_t kUpdatePieces[] = {
    0x55, 0x56, 0x57, 0x48, 0x81, 0xEC, 0xC0, 0x00, 0x00, 0x00, 0x48, 0x8D, 0xAC, 0x24, 0x80, 0x00,
    0x00, 0x00, 0x48, 0xC7, 0x45, 0x38, 0xFE, 0xFF, 0xFF, 0xFF, 0x48, 0x8B, 0x05, any, any, any,
    any, 0x48, 0x85, 0xD2, 0x0F, 0x84, 0xC2, 0x01, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x0F, 0x84, 0xB9,
    0x01, 0x00, 0x00, 0x41, 0xB0, 0x01, 0x31, 0xC0, 0xF0, 0x44, 0x0F, 0xB0, 0x05, any, any, any,
    any, 0x0F, 0x85, 0x2F, 0x01, 0x00, 0x00, 0x48, 0x8B, 0x05, any, any, any, any, 0x48, 0xD1,
    0xE0, 0x48, 0x85, 0xC0, 0x0F, 0x85, 0x4A, 0x01, 0x00, 0x00, 0x31, 0xC0, 0x44, 0x0F, 0xB6, 0x05,
    any, any, any, any, 0x48, 0x83, 0x3D, any, any, any, any, 0xFF, 0x0F, 0x84, 0x5B, 0x01,
    0x00, 0x00, 0x89, 0x45, 0x30, 0x48, 0x01, 0xCA, 0x48, 0x89, 0x4D, 0x20, 0x48, 0x89, 0x55, 0x18
};

template<size_t N>
bool matches(const uint8_t* code, const uint16_t (&pat)[N])
{
    for (size_t i = 0; i < N; ++i)
        if (pat[i] != any && pat[i] != code[i]) return false;
    return true;
}

uintptr_t rel_target(uintptr_t src, const uint8_t* bytes, size_t off)
{
    int32_t rel = 0;
    std::memcpy(&rel, bytes + off, sizeof(rel));
    return src + off + 4 + static_cast<int64_t>(rel);
}

bool in_host_module(uintptr_t a, size_t n, bool want_exec)
{
    MEMORY_BASIC_INFORMATION m{};
    if (!VirtualQuery(reinterpret_cast<void*>(a), &m, sizeof(m)) ||
        m.AllocationBase != GetModuleHandleW(nullptr) ||
        m.State != MEM_COMMIT || m.Type != MEM_IMAGE ||
        (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
        return false;
    }
    const DWORD acc = m.Protect & 0xFF;
    const bool exec = acc == PAGE_EXECUTE || acc == PAGE_EXECUTE_READ ||
                      acc == PAGE_EXECUTE_WRITECOPY || acc == PAGE_EXECUTE_READWRITE;
    return exec == want_exec && n <= m.RegionSize &&
           (a - reinterpret_cast<uintptr_t>(m.BaseAddress)) <= m.RegionSize - n;
}

template<size_t N>
bool matches_update(uintptr_t addr, const uint16_t (&pat)[N])
{
    uint8_t code[N]{};
    return in_host_module(addr, N, true) && safe_read(addr, code, N) && matches(code, pat);
}

RefreshApi g_api = nullptr;
bool g_checked_api = false;
int g_direct_state = 0;
uintptr_t g_filled_fn = 0;
uintptr_t g_note_fn = 0;
uint64_t g_retry_after_ms = 0;
bool g_ready = false;

bool init_direct()
{
    if (g_direct_state != 0) return g_direct_state > 0;
    const uint64_t now = GetTickCount64();
    if (now < g_retry_after_ms) return false;

    auto later = [&]() { g_direct_state = 0; g_retry_after_ms = now + 2000ull; return false; };
    auto fail = [&](const char* why) { g_direct_state = -1; logf("GPU refresh unavailable: %s", why); return false; };

    if (!g_game_base) return later();
    uint8_t j[5]{}, r[14]{};
    if (!safe_read(g_game_base + kRvaFill0, j, sizeof(j)) || j[0] != 0xE9) return later();

    int32_t rel = 0;
    std::memcpy(&rel, j + 1, 4);
    const uintptr_t to = g_game_base + kRvaFill0 + 5 + static_cast<int64_t>(rel);
    uintptr_t hook = to;
    if (!in_host_module(hook, std::size(kVertexCopy), true)) {
        if (!safe_read(to, r, sizeof(r)) || r[0] != 0xFF || r[1] != 0x25 || r[2] || r[3] || r[4] || r[5])
            return later();
        std::memcpy(&hook, r + 6, 8);
    }

    uint8_t v[256]{};
    const bool combined_vodka = in_host_module(hook, std::size(kVertexCopy), true) &&
                                safe_read(hook, v, std::size(kVertexCopy)) && matches(v, kVertexCopy);
    const bool combined_lmb   = !combined_vodka && in_host_module(hook, std::size(kVertexCopyLmb), true) &&
                                safe_read(hook, v, std::size(kVertexCopyLmb)) && matches(v, kVertexCopyLmb);
    const bool combined = combined_vodka || combined_lmb;
    const bool split = !combined && in_host_module(hook, std::size(kSplitCopy), true) &&
                       safe_read(hook, v, std::size(kSplitCopy)) && matches(v, kSplitCopy);

    uintptr_t globals = 0;
    uintptr_t filled = 0;
    uintptr_t note = 0;
    bool auto_detected = false;

    if (combined || split) {
        const size_t first = combined ? 0x56 : 0x54;
        globals = rel_target(hook, v, first);
        if (in_host_module(globals, 24, false) &&
            rel_target(hook, v, first + 10) == globals + 8 &&
            rel_target(hook, v, first + 20) == globals + 16) {
            const size_t filled_off = combined_vodka ? 0x82 : (combined_lmb ? 0x81 : 0x96);
            filled = rel_target(hook, v, filled_off);
            if (combined) {
                if (!matches_update(filled, kUpdate) && !matches_update(filled, kUpdateWithRbx) &&
                    !matches_update(filled, kUpdateWithR15) && !matches_update(filled, kUpdateVodkaCur)) {
                    filled = 0; // fall through to universal auto-discovery
                }
            } else {
                note = rel_target(hook, v, 0x8a);
                if (!matches_update(note, kNoteWindows) || !matches_update(filled, kUpdatePieces)) {
                    filled = 0; note = 0; // fall through to universal auto-discovery
                }
            }
        }
    }

    // Universal auto-discovery fallback: works across ANY future VODKA / LMB / LARP / Zen5 build
    // without hardcoding compiler-specific prologues!
    if (!filled) {
        if (!in_host_module(hook, sizeof(v), true) || !safe_read(hook, v, sizeof(v)))
            return fail("vertex callback unreadable");

        size_t found_at = 0;
        globals = 0;
        for (size_t i = 0; i + 7 < sizeof(v); ++i) {
            if ((v[i] == 0x48 || v[i] == 0x4C) && v[i + 1] == 0x8B && (v[i + 2] & 0xC7) == 0x05) {
                const uintptr_t cand = rel_target(hook, v, i + 3);
                uint64_t wg[3]{};
                if (in_host_module(cand, 24, false) && safe_read(cand, wg, sizeof(wg)) &&
                    wg[0] == g_game_base + kRvaWinA &&
                    wg[1] == g_game_base + kRvaWinSize &&
                    wg[2] == g_game_base + kRvaWinB) {
                    globals = cand;
                    found_at = i + 7;
                    break;
                }
            }
        }
        if (!globals) return later();

        auto valid_prologue = [](uintptr_t fn) -> bool {
            uint8_t p[4]{};
            if (!in_host_module(fn, 16, true) || !safe_read(fn, p, sizeof(p))) return false;
            return p[0] == 0x55 || p[0] == 0x53 || p[0] == 0x56 || p[0] == 0x57 ||
                   p[0] == 0x41 || p[0] == 0x48 || p[0] == 0x40;
        };

        uintptr_t calls[4]{};
        int ncalls = 0;
        const size_t scan_end = std::min(sizeof(v) - 5, found_at + 110);
        for (size_t i = found_at; i < scan_end; ++i) {
            if (v[i] == 0xC3) break; // end of vertex_copy function
            if (v[i] == 0xE8) {
                const uintptr_t tgt = rel_target(hook, v, i + 1);
                if (valid_prologue(tgt)) {
                    if (ncalls < 4) calls[ncalls++] = tgt;
                    i += 4;
                }
            }
        }
        if (ncalls == 1) {
            note = 0;
            filled = calls[0];
            auto_detected = true;
        } else if (ncalls >= 2) {
            note = calls[ncalls - 2];
            filled = calls[ncalls - 1];
            auto_detected = true;
        } else {
            return fail("auto-discovery found no valid GPU refresh call");
        }
    }

    uint64_t wg[3]{};
    if (!safe_read(globals, wg, sizeof(wg)) ||
        wg[0] != g_game_base + kRvaWinA || wg[1] != g_game_base + kRvaWinSize || wg[2] != g_game_base + kRvaWinB)
        return later();

    g_note_fn = note;
    g_filled_fn = filled;
    g_direct_state = 1;
    g_ready = true;
    logf("GPU refresh ready (%s)! filled=0x%016llX note=0x%016llX",
         auto_detected ? "auto-detected" : "signature",
         static_cast<unsigned long long>(filled), static_cast<unsigned long long>(note));
    return true;
}

bool refresh_range(uintptr_t mem, size_t len)
{
    if (!mem || !len || len > (256u << 20)) return false;
    if (!g_checked_api) {
        g_checked_api = true;
        HMODULE host = GetModuleHandleW(nullptr);
        auto fn = reinterpret_cast<RefreshApi>(GetProcAddress(host, "larp_refresh"));
        auto query = reinterpret_cast<ContractApi>(GetProcAddress(host, "larp_refresh_version"));
        if (fn && query && query() == 1) {
            g_api = fn;
            g_ready = true;
        }
    }
    if (g_api) return g_api(mem, len) != 0;
    if (!init_direct()) return false;
    MlWindows w{};
    if (!safe_read(g_game_base + kRvaWinA, &w.cpu, 8) ||
        !safe_read(g_game_base + kRvaWinSize, &w.size, 8) ||
        !safe_read(g_game_base + kRvaWinB, &w.gpu, 8) || !w.size) {
        return false;
    }
    if (g_note_fn) {
        reinterpret_cast<NoteFn>(g_note_fn)(&w);
        reinterpret_cast<PiecesFn>(g_filled_fn)(mem, len);
    } else {
        reinterpret_cast<FilledFn>(g_filled_fn)(&w, mem, len);
    }
    return true;
}

} // namespace gpu_refresh

// ---- Head Mesh & 29-Slider Sculpting Math ------------------------------------------------------

struct Landmarks {
    float tipY = 0, tipZ = 0, mZ = 0, mouthZ = 0, pogZ = 0, subZ = 0;
    float eyeZ = 0, browZ = 0, foreZ = 0, L = 0;
    bool valid = false;
};

struct HeadMesh {
    uintptr_t at = 0;
    uint32_t n = 0;
    float base[3]{};
    float step[3]{};
    std::vector<uint64_t> orig;
    std::vector<uint64_t> cur;
    std::vector<double> P;
    std::vector<std::vector<float>> morph_deltas; // per-face 3 * n floats bound from g_custom_morphs
    std::vector<uint32_t> nb;       // 6 * n seam-safe spatial neighbor indices for delta smoothing
    std::vector<uint8_t> nb_cnt;    // n neighbor counts (0..6)
    Landmarks lm;
    bool applied = false;
};

struct CustomFaceMorph {
    std::wstring name;  // display stem without .face extension
    std::wstring fname; // full filename
    uint32_t count = 0;
    std::vector<float> orig;  // 3 * count
    std::vector<float> delta; // 3 * count
    std::vector<uint32_t> z_order;
    std::vector<uint8_t> albedo_bc1; // optional LFSM v2 embedded 1024x1024 BC1 (699048 B)
    std::vector<uint8_t> normal_bc5; // optional LFSM v2 embedded 1024x1024 BC5 (1398096 B)
};

std::vector<CustomFaceMorph> g_custom_morphs;

bool load_one_face_file(const wchar_t* path, const wchar_t* fname, CustomFaceMorph& out)
{
    FILE* f = _wfopen(path, L"rb");
    if (!f) return false;
    struct { char magic[4]; uint32_t ver, count, flags; } hdr{};
    if (std::fread(&hdr, sizeof(hdr), 1, f) != 1 || std::memcmp(hdr.magic, "LFSM", 4) != 0 ||
        (hdr.ver != 1 && hdr.ver != 2) || hdr.count < 1000 || hdr.count > 200000) {
        std::fclose(f);
        return false;
    }
    std::vector<float> raw(size_t(hdr.count) * 6);
    if (std::fread(raw.data(), sizeof(float), raw.size(), f) != raw.size()) {
        std::fclose(f);
        return false;
    }

    out = CustomFaceMorph{};
    if (hdr.ver == 2) {
        if (hdr.flags & 1u) {
            uint32_t len = 0;
            if (std::fread(&len, 4, 1, f) == 1 && len == 699048u) {
                out.albedo_bc1.resize(len);
                if (std::fread(out.albedo_bc1.data(), 1, len, f) != len) out.albedo_bc1.clear();
            }
        }
        if (hdr.flags & 2u) {
            uint32_t len = 0;
            if (std::fread(&len, 4, 1, f) == 1 && len == 1398096u) {
                out.normal_bc5.resize(len);
                if (std::fread(out.normal_bc5.data(), 1, len, f) != len) out.normal_bc5.clear();
            }
        }
    }
    std::fclose(f);

    out.fname = fname;
    out.name = fname;
    if (out.name.size() > 5 && _wcsicmp(out.name.c_str() + out.name.size() - 5, L".face") == 0)
        out.name.resize(out.name.size() - 5);
    out.count = hdr.count;
    out.orig.resize(size_t(hdr.count) * 3);
    out.delta.resize(size_t(hdr.count) * 3);
    out.z_order.resize(hdr.count);
    for (uint32_t i = 0; i < hdr.count; ++i) {
        out.orig[3 * i + 0]  = raw[6 * i + 0];
        out.orig[3 * i + 1]  = raw[6 * i + 1];
        out.orig[3 * i + 2]  = raw[6 * i + 2];
        out.delta[3 * i + 0] = raw[6 * i + 3];
        out.delta[3 * i + 1] = raw[6 * i + 4];
        out.delta[3 * i + 2] = raw[6 * i + 5];
        out.z_order[i] = i;
    }
    std::sort(out.z_order.begin(), out.z_order.end(), [&](uint32_t a, uint32_t b) {
        return out.orig[3 * a + 2] < out.orig[3 * b + 2];
    });
    return true;
}

void sync_custom_face_skin_for_sel(int idx)
{
    if (idx >= 1 && idx <= static_cast<int>(g_custom_morphs.size())) {
        const auto& cm = g_custom_morphs[idx - 1];
        if (!cm.albedo_bc1.empty() || !cm.normal_bc5.empty()) {
            d3d12_tex_swap::request_swap(
                cm.albedo_bc1.empty() ? nullptr : cm.albedo_bc1.data(), cm.albedo_bc1.size(),
                cm.normal_bc5.empty() ? nullptr : cm.normal_bc5.data(), cm.normal_bc5.size());
            return;
        }
    }
    d3d12_tex_swap::request_swap(nullptr, 0, nullptr, 0);
}

void load_all_custom_face_morphs()
{
    g_custom_morphs.clear();
    if (!g_data_dir[0] && !g_dll_dir[0]) return;

    auto scan_dir = [&](const wchar_t* folder) {
        wchar_t pat[MAX_PATH]{};
        swprintf(pat, MAX_PATH, L"%ls*.face", folder);
        WIN32_FIND_DATAW fd{};
        HANDLE hf = FindFirstFileW(pat, &fd);
        if (hf == INVALID_HANDLE_VALUE) return;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring stem = fd.cFileName;
            if (stem.size() > 5 && _wcsicmp(stem.c_str() + stem.size() - 5, L".face") == 0)
                stem.resize(stem.size() - 5);
            bool dup = false;
            for (const auto& ex : g_custom_morphs)
                if (_wcsicmp(ex.name.c_str(), stem.c_str()) == 0) { dup = true; break; }
            if (dup) continue;
            wchar_t full[MAX_PATH]{};
            swprintf(full, MAX_PATH, L"%ls%ls", folder, fd.cFileName);
            CustomFaceMorph m{};
            if (load_one_face_file(full, fd.cFileName, m)) {
                char nm_utf8[128]{};
                WideCharToMultiByte(CP_UTF8, 0, m.name.c_str(), -1, nm_utf8, sizeof(nm_utf8), nullptr, nullptr);
                logf("Preloaded custom face #%zu: '%s' (%u verts, skin alb=%zu nrm=%zu)",
                     g_custom_morphs.size() + 1, nm_utf8, m.count, m.albedo_bc1.size(), m.normal_bc5.size());
                d3d12_tex_swap::register_skin_signatures(
                    m.albedo_bc1.empty() ? nullptr : m.albedo_bc1.data(), m.albedo_bc1.size(),
                    m.normal_bc5.empty() ? nullptr : m.normal_bc5.data(), m.normal_bc5.size());
                g_custom_morphs.push_back(std::move(m));
            }
        } while (FindNextFileW(hf, &fd) && g_custom_morphs.size() < 32);
        FindClose(hf);
    };

    wchar_t sub[MAX_PATH]{};
    swprintf(sub, MAX_PATH, L"%lsface\\", g_data_dir);  scan_dir(sub);
    swprintf(sub, MAX_PATH, L"%lsfaces\\", g_data_dir); scan_dir(sub);
    scan_dir(g_data_dir);
    swprintf(sub, MAX_PATH, L"%lsface\\", g_dll_dir);   scan_dir(sub);
    swprintf(sub, MAX_PATH, L"%lsfaces\\", g_dll_dir);  scan_dir(sub);
    scan_dir(g_dll_dir);

    std::sort(g_custom_morphs.begin(), g_custom_morphs.end(), [](const CustomFaceMorph& a, const CustomFaceMorph& b) {
        return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    // Optional vanilla Lucia fallback skin (check LuciaFaceSculpt\ first, then legacy mods\ root)
    const wchar_t* van_dirs[2] = { g_data_dir, g_dll_dir };
    for (const wchar_t* vd : van_dirs) {
        wchar_t van_path[MAX_PATH]{};
        swprintf(van_path, MAX_PATH, L"%lsvanilla_lucia.skin", vd);
        if (FILE* vf = _wfopen(van_path, L"rb")) {
            struct { char magic[4]; uint32_t alb_len, nrm_len; } vh{};
            bool ok = false;
            if (std::fread(&vh, sizeof(vh), 1, vf) == 1 && std::memcmp(vh.magic, "LFSK", 4) == 0 &&
                vh.alb_len == 699048u && vh.nrm_len == 1398096u) {
                std::vector<uint8_t> va(vh.alb_len), vn(vh.nrm_len);
                if (std::fread(va.data(), 1, va.size(), vf) == va.size() &&
                    std::fread(vn.data(), 1, vn.size(), vf) == vn.size()) {
                    d3d12_tex_swap::set_vanilla_fallback(va.data(), va.size(), vn.data(), vn.size());
                    logf("Loaded vanilla_lucia.skin fallback (alb=%u nrm=%u)", vh.alb_len, vh.nrm_len);
                    ok = true;
                }
            }
            std::fclose(vf);
            if (ok) break;
        }
    }
    // Load LFE2 512x512 BC7 live eye iris pack (check LuciaFaceSculpt\ first, then legacy mods\ root)
    wchar_t eye_path[MAX_PATH]{};
    swprintf(eye_path, MAX_PATH, L"%lslucia_eyes.bin", g_data_dir);
    bool eyes_ok = d3d12_tex_swap::load_eye_pack(eye_path);
    if (!eyes_ok) {
        swprintf(eye_path, MAX_PATH, L"%lslucia_eyes.bin", g_dll_dir);
        eyes_ok = d3d12_tex_swap::load_eye_pack(eye_path);
    }
    if (eyes_ok) logf("Loaded lucia_eyes.bin (LFE2 clean-sclera + 360-deg live BC7 eye pack)");
    else logf("WARN: lucia_eyes.bin (LFE2) not found (live eye iris swap disabled)");
    logf("Total preloaded custom faces: %zu", g_custom_morphs.size());
}

void bind_custom_morphs_to_head(HeadMesh& h)
{
    h.morph_deltas.clear();
    if (g_custom_morphs.empty() || h.n == 0) return;
    h.morph_deltas.resize(g_custom_morphs.size());

    constexpr float kMaxTol = 0.0250f;
    constexpr float kMaxTol2 = kMaxTol * kMaxTol;
    constexpr float kExact2 = 0.0004f * 0.0004f;
    for (size_t fi = 0; fi < g_custom_morphs.size(); ++fi) {
        const auto& cm = g_custom_morphs[fi];
        auto& out = h.morph_deltas[fi];
        out.assign(size_t(h.n) * 3, 0.f);
        const auto& zo = cm.z_order;
        const auto& mo = cm.orig;
        const auto& md = cm.delta;
        uint32_t matched = 0;
        for (uint32_t i = 0; i < h.n; ++i) {
            const float px = static_cast<float>(h.P[3 * i + 0]);
            const float py = static_cast<float>(h.P[3 * i + 1]);
            const float pz = static_cast<float>(h.P[3 * i + 2]);
            auto it = std::lower_bound(zo.begin(), zo.end(), pz - kMaxTol, [&](uint32_t idx, float val) {
                return mo[3 * idx + 2] < val;
            });
            float best_d2[4] = {kMaxTol2, kMaxTol2, kMaxTol2, kMaxTol2};
            uint32_t best_j[4] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};
            for (; it != zo.end(); ++it) {
                const uint32_t j = *it;
                const float dz = mo[3 * j + 2] - pz;
                if (dz > kMaxTol) break;
                const float dx = mo[3 * j + 0] - px;
                const float dy = mo[3 * j + 1] - py;
                const float d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < best_d2[3]) {
                    int pos = 3;
                    while (pos > 0 && d2 < best_d2[pos - 1]) {
                        best_d2[pos] = best_d2[pos - 1];
                        best_j[pos] = best_j[pos - 1];
                        --pos;
                    }
                    best_d2[pos] = d2;
                    best_j[pos] = j;
                }
            }
            if (best_j[0] != 0xFFFFFFFFu) {
                if (best_d2[0] <= kExact2) {
                    out[3 * i + 0] = md[3 * best_j[0] + 0];
                    out[3 * i + 1] = md[3 * best_j[0] + 1];
                    out[3 * i + 2] = md[3 * best_j[0] + 2];
                } else {
                    double wsum = 0.0, sx = 0.0, sy = 0.0, sz = 0.0;
                    for (int k = 0; k < 4; ++k) {
                        if (best_j[k] == 0xFFFFFFFFu) break;
                        const double w = 1.0 / (double(best_d2[k]) + 1e-8);
                        wsum += w;
                        sx += w * md[3 * best_j[k] + 0];
                        sy += w * md[3 * best_j[k] + 1];
                        sz += w * md[3 * best_j[k] + 2];
                    }
                    if (wsum > 0.0) {
                        out[3 * i + 0] = static_cast<float>(sx / wsum);
                        out[3 * i + 1] = static_cast<float>(sy / wsum);
                        out[3 * i + 2] = static_cast<float>(sz / wsum);
                    }
                }
                ++matched;
            }
        }
        logf("Bound custom face #%zu to head: %u/%u verts", fi + 1, matched, h.n);
    }
}

inline void fm_dec(uint64_t q, uint32_t& a, uint32_t& b, uint32_t& c)
{
    a = static_cast<uint32_t>((((q >> 16) & 0xFFFF) << 8) | (q & 0xFF));
    b = static_cast<uint32_t>((((q >> 32) & 0xFFFF) << 8) | ((q >> 8) & 0xFF));
    c = static_cast<uint32_t>(q >> 48);
}

inline uint64_t fm_enc(uint32_t a, uint32_t b, uint32_t c)
{
    return (uint64_t(a >> 8) << 16) | uint64_t(a & 0xFF) |
           (uint64_t((b >> 8) & 0xFFFF) << 32) | (uint64_t(b & 0xFF) << 8) |
           (uint64_t(c & 0xFFFF) << 48);
}

uint64_t fm_encode(const HeadMesh& h, double x, double y, double z)
{
    auto q = [](double v, double base, double step, double hi) {
        const double t = std::round((v - base) / step);
        return static_cast<uint32_t>(t < 0 ? 0 : t > hi ? hi : t);
    };
    return fm_enc(q(z, h.base[0], h.step[0], 16777215.0),
                  q(y, h.base[1], h.step[1], 16777215.0),
                  q(x, h.base[2], h.step[2], 65535.0));
}

inline bool is_lucia_head_sig(uint64_t sig)
{
    return sig == kFmSigL0 || sig == kFmSigL1 || sig == kFmSigL2 || sig == kFmSigL3;
}

bool parse_head_hdr(uintptr_t at, const uint8_t* b, uint32_t& out_n, float out_base[3], float out_step[3], uint64_t& out_nrm8)
{
    uint64_t sig = 0;
    std::memcpy(&sig, b, 8);
    if (!is_lucia_head_sig(sig)) return false;
    std::memcpy(out_base, b + 0x60, 12);
    std::memcpy(out_step, b + 0x70, 12);
    uint32_t mn = 0xFFFFFFFFu;
    for (int s = 1; s < 23; ++s) {
        uint32_t v = 0;
        std::memcpy(&v, b + s * 4, 4);
        const uint32_t off = (v >> 8) * 2;
        if (v && s * 4 < 0x5C && off > 0x80 && off < mn) mn = off;
    }
    if (mn == 0xFFFFFFFFu) return false;
    out_n = (mn - 0x80) / 8;
    if (out_n < 400 || out_n > 200000) return false;
    uint32_t v2 = 0;
    std::memcpy(&v2, b + 8, 4);
    const uint32_t noff = (v2 >> 8) * 2;
    out_nrm8 = 0;
    return safe_read(at + noff, &out_nrm8, 8);
}

bool is_lucia_nrm(uint64_t nrm8)
{
    return nrm8 == kLuciaNrm1 || nrm8 == kLuciaNrm2 ||
           nrm8 == kLuciaNrmL1 || nrm8 == kLuciaNrmL2 || nrm8 == kLuciaNrmL3;
}

bool head_still_valid(const HeadMesh& h)
{
    uint8_t hdr[0x80]{};
    if (!h.at || !safe_read(h.at, hdr, sizeof(hdr))) return false;
    uint32_t n = 0;
    float base[3]{}, step[3]{};
    uint64_t nrm8 = 0;
    return parse_head_hdr(h.at, hdr, n, base, step, nrm8) &&
           n == h.n && is_lucia_nrm(nrm8) &&
           std::memcmp(base, h.base, 12) == 0 && std::memcmp(step, h.step, 12) == 0;
}

bool head_holds(const HeadMesh& h, const std::vector<uint64_t>& words)
{
    if (!h.at || h.n == 0 || words.size() != h.n || !head_still_valid(h)) return false;
    std::vector<uint64_t> now(h.n);
    return safe_read(h.at + 0x80, now.data(), size_t(h.n) * 8) &&
           std::memcmp(now.data(), words.data(), size_t(h.n) * 8) == 0;
}

bool compute_landmarks(HeadMesh& h)
{
    h.lm = Landmarks{};
    if (h.n < 400 || h.P.size() != size_t(h.n) * 3) return false;
    uint32_t t = 0;
    for (uint32_t i = 1; i < h.n; ++i)
        if (h.P[3 * i + 1] < h.P[3 * t + 1]) t = i;
    h.lm.tipY = static_cast<float>(h.P[3 * t + 1]);
    h.lm.tipZ = static_cast<float>(h.P[3 * t + 2]);
    float mZ = 1e9f;
    for (uint32_t i = 0; i < h.n; ++i) {
        const float x = static_cast<float>(h.P[3 * i + 0]);
        const float y = static_cast<float>(h.P[3 * i + 1]);
        const float z = static_cast<float>(h.P[3 * i + 2]);
        if (std::fabs(x) < 0.006f && y < h.lm.tipY + 0.035f && z < h.lm.tipZ && z < mZ)
            mZ = z;
    }
    const float L = h.lm.tipZ - mZ;
    if (!(L > 0.05f && L < 0.13f)) return false;
    h.lm.L      = L;
    h.lm.mZ     = mZ;
    h.lm.subZ   = h.lm.tipZ - 0.21f * L;
    h.lm.mouthZ = h.lm.tipZ - 0.43f * L;
    h.lm.pogZ   = h.lm.tipZ - 0.80f * L;
    h.lm.eyeZ   = h.lm.tipZ + 0.34f * L;
    h.lm.browZ  = h.lm.tipZ + 0.52f * L;
    h.lm.foreZ  = h.lm.tipZ + 0.80f * L;
    h.lm.valid  = true;

    // Precompute up to 6 seam-safe spatial neighbors per vertex (runs once per captured head, <8 ms)
    // Used to Laplacian-smooth slider deltas so stacked sliders never crease, pinch, or step.
    constexpr uint32_t kMaxNb = 6;
    h.nb.assign(size_t(h.n) * kMaxNb, 0);
    h.nb_cnt.assign(h.n, 0);
    std::vector<uint32_t> zord(h.n);
    for (uint32_t i = 0; i < h.n; ++i) zord[i] = i;
    std::sort(zord.begin(), zord.end(), [&](uint32_t a, uint32_t b) {
        return h.P[3 * a + 2] < h.P[3 * b + 2];
    });
    const double max_r2 = 0.0085 * 0.0085;
    const double min_r2 = 0.00015 * 0.00015;
    const double mZ_seam = h.lm.mouthZ;
    const double eZ_seam = h.lm.eyeZ;
    const double tipY    = h.lm.tipY;
    for (uint32_t pos = 0; pos < h.n; ++pos) {
        const uint32_t i = zord[pos];
        const double px = h.P[3 * i + 0], py = h.P[3 * i + 1], pz = h.P[3 * i + 2];
        const bool in_mouth_x = (std::fabs(px) < 0.030 && (py - tipY) < 0.038);
        const bool in_eye_x   = (std::fabs(px) > 0.015 && std::fabs(px) < 0.048 && (py - tipY) < 0.045);
        uint32_t best_id[kMaxNb]{};
        double   best_d2[kMaxNb];
        for (uint32_t k = 0; k < kMaxNb; ++k) best_d2[k] = max_r2;
        uint8_t cnt = 0;

        auto consider = [&](uint32_t j) {
            const double qx = h.P[3 * j + 0], qy = h.P[3 * j + 1], qz = h.P[3 * j + 2];
            // Never smooth across the mouth slit or eye opening slit
            if (in_mouth_x && ((pz - mZ_seam) * (qz - mZ_seam) < 0.0) &&
                std::fabs(pz - mZ_seam) < 0.006 && std::fabs(qz - mZ_seam) < 0.006) return;
            if (in_eye_x && ((pz - eZ_seam) * (qz - eZ_seam) < 0.0) &&
                std::fabs(pz - eZ_seam) < 0.005 && std::fabs(qz - eZ_seam) < 0.005) return;
            const double dx = px - qx, dy = py - qy, dz = pz - qz;
            const double d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < min_r2 || d2 >= best_d2[kMaxNb - 1]) return;
            uint32_t ins = kMaxNb - 1;
            while (ins > 0 && d2 < best_d2[ins - 1]) {
                best_d2[ins] = best_d2[ins - 1];
                best_id[ins] = best_id[ins - 1];
                --ins;
            }
            best_d2[ins] = d2;
            best_id[ins] = j;
            if (cnt < kMaxNb) ++cnt;
        };

        for (uint32_t p2 = pos; p2-- > 0;) {
            const uint32_t j = zord[p2];
            if (pz - h.P[3 * j + 2] > 0.0085) break;
            consider(j);
        }
        for (uint32_t p2 = pos + 1; p2 < h.n; ++p2) {
            const uint32_t j = zord[p2];
            if (h.P[3 * j + 2] - pz > 0.0085) break;
            consider(j);
        }
        h.nb_cnt[i] = cnt;
        for (uint8_t k = 0; k < cnt; ++k) h.nb[size_t(i) * kMaxNb + k] = best_id[k];
    }
    return true;
}

inline float ss(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

float jaw_weight(float side, float depth, float height, const Landmarks& m)
{
    const float front  = 1.f - ss(0.050f, 0.100f, depth);
    const float center = 1.f - ss(0.024f, 0.070f, side);
    const float mouth  = 1.f - ss(0.018f, m.mouthZ - m.mZ + 0.010f, std::fabs(height - m.mouthZ));
    return 1.f - front * center * mouth;
}

void eval_sliders(const float vals[SL_COUNT], const float p[3], const Landmarks& m, float d[3])
{
    d[0] = d[1] = d[2] = 0.f;
    const float X = p[0], Y = p[1], Z = p[2];
    const float ax = std::fabs(X);
    const float sx = X < 0.f ? -1.f : (X > 0.f ? 1.f : 0.f);
    const float ry = Y - m.tipY;

    const float jw = jaw_weight(ax, ry, Z, m);
    const float jy = 1.f - ss(0.104f, 0.144f, ry);

    // Tab 0: Cheeks
    if (vals[SL_CHEEK_S] != 0.f) {
        const float w = ss(m.mouthZ - 0.024f, m.mouthZ - 0.002f, Z) *
                        (1.f - ss(m.tipZ + 0.006f, m.tipZ + 0.022f, Z)) *
                        ss(0.022f, 0.038f, ax) * (1.f - ss(0.068f, 0.084f, ax)) *
                        (1.f - ss(0.080f, 0.112f, ry));
        d[0] += sx * 0.75f * 0.020f * vals[SL_CHEEK_S] * w;
        d[1] += -0.66f * 0.020f * vals[SL_CHEEK_S] * w;
    }
    if (vals[SL_NASO_FILL] != 0.f) {
        const float w = ss(m.mouthZ - 0.014f, m.mouthZ + 0.002f, Z) *
                        (1.f - ss(m.subZ + 0.004f, m.tipZ + 0.012f, Z)) *
                        ss(0.014f, 0.026f, ax) * (1.f - ss(0.044f, 0.060f, ax)) *
                        (1.f - ss(0.045f, 0.075f, ry));
        d[0] += sx * 0.35f * 0.015f * vals[SL_NASO_FILL] * w;
        d[1] += -0.90f * 0.015f * vals[SL_NASO_FILL] * w;
    }
    if (vals[SL_APPLE_CHEEK] != 0.f) {
        const float w = ss(m.tipZ - 0.008f, m.tipZ + 0.004f, Z) *
                        (1.f - ss(m.eyeZ - 0.012f, m.eyeZ - 0.002f, Z)) *
                        ss(0.016f, 0.030f, ax) * (1.f - ss(0.048f, 0.066f, ax)) *
                        (1.f - ss(0.055f, 0.085f, ry));
        d[0] += sx * 0.30f * 0.014f * vals[SL_APPLE_CHEEK] * w;
        d[1] += -0.92f * 0.014f * vals[SL_APPLE_CHEEK] * w;
        d[2] += 0.20f * 0.010f * vals[SL_APPLE_CHEEK] * w;
    }
    if (vals[SL_CHEEK_O] != 0.f || vals[SL_CHEEK_U] != 0.f) {
        const float zyg = ss(m.tipZ - 0.020f, m.tipZ + 0.002f, Z) *
                          (1.f - ss(m.tipZ + 0.014f, m.tipZ + 0.030f, Z)) *
                          ss(0.028f, 0.056f, ax) * (1.f - ss(0.088f, 0.122f, ry));
        d[0] += sx * vals[SL_CHEEK_O] * zyg;
        // Curved cheek compensation when narrowing cheekbones so side cheek never flattens/dents
        if (vals[SL_CHEEK_O] < 0.f)
            d[1] += vals[SL_CHEEK_O] * 0.20f * zyg;
        d[2] += vals[SL_CHEEK_U] * zyg;
    }

    // Tab 1: Nose (Tapered Nose-Only Pyramid Mask — NEVER touches eyes or inner eye corners!)
    if (vals[SL_NOSE_ALL_F] != 0.f || vals[SL_NOSE_ALL_U] != 0.f) {
        // Real human nose tapers from nostril base (|X|<=24mm) up to narrow bridge between eyes (|X|<=12.5mm).
        // Inner eye corners sit at |X|~15.5mm, Z~eyeZ — tapering wx with Z + explicit eye-socket exclusion
        // guarantees ZERO stretching or movement of the eyes/eyelids!
        const float z_up = ss(m.tipZ - 0.002f, m.eyeZ - 0.002f, Z);
        const float x_in  = 0.0140f - 0.0080f * z_up; // 14mm at nostrils -> 6mm at bridge
        const float x_out = 0.0245f - 0.0115f * z_up; // 24.5mm at nostrils -> 13mm at bridge
        const float wz = ss(m.subZ - 0.010f, m.subZ + 0.003f, Z) *
                         (1.f - ss(m.eyeZ - 0.002f, m.eyeZ + 0.012f, Z));
        const float wx = 1.f - ss(x_in, x_out, ax);
        const float wy = 1.f - ss(0.028f, 0.048f, ry);
        // Hard eye-socket guard: strictly 0 on inner eye corners & eyelids (|X|>=13.5mm near eyeZ)
        const float eye_band = ss(m.eyeZ - 0.018f, m.eyeZ - 0.008f, Z) *
                               (1.f - ss(m.eyeZ + 0.008f, m.eyeZ + 0.018f, Z));
        const float eye_guard = 1.f - eye_band * ss(0.0105f, 0.0145f, ax);
        const float nw_all = wz * wx * wy * eye_guard;
        d[1] += -vals[SL_NOSE_ALL_F] * nw_all;
        d[2] +=  vals[SL_NOSE_ALL_U] * nw_all;
    }
    if (vals[SL_NOSE_CURVE] != 0.f) {
        // Smooth C1 cosine bell centered on mid-dorsum (strictly narrow between eyes so eyes NEVER move!)
        const float midZ = 0.52f * m.tipZ + 0.48f * m.eyeZ;
        const float hz   = std::max(0.011f, (m.eyeZ - m.tipZ) * 0.50f);
        const float tz   = std::clamp(std::fabs(Z - midZ) / hz, 0.f, 1.f);
        const float wz   = 0.5f * (1.f + std::cos(tz * 3.14159265f));
        const float z_up = ss(m.tipZ, m.eyeZ, Z);
        const float wx   = 1.f - ss(0.007f - 0.002f * z_up, 0.015f - 0.003f * z_up, ax);
        const float wy   = 1.f - ss(0.022f, 0.040f, ry);
        d[1] += -vals[SL_NOSE_CURVE] * wz * wx * wy;
    }
    if (vals[SL_NOSE_TIP_S] != 0.f) {
        const float cy = m.tipY + 0.017f;
        const float cz = m.tipZ - 0.001f;
        const float dy = Y - (m.tipY + 0.009f);
        const float dz = Z - cz;
        const float r = std::sqrt(X * X + dy * dy * 0.70f + dz * dz);
        const float w = (1.f - ss(0.004f, 0.028f, r)) *
                        ss(m.subZ - 0.007f, m.subZ + 0.002f, Z) *
                        (1.f - ss(0.026f, 0.044f, ry));
        const float v = std::max(-0.36f, vals[SL_NOSE_TIP_S]) * w;
        d[0] += X * v * 0.80f;
        d[1] += (Y - cy) * v * 0.72f;
        d[2] += (Z - cz) * v * 0.78f;
    }
    if (vals[SL_NOSE_W] != 0.f) {
        const float nw = ss(m.subZ - 0.008f, m.subZ + 0.001f, Z) *
                         (1.f - ss(m.tipZ + 0.005f, m.tipZ + 0.020f, Z)) *
                         (1.f - ss(0.014f, 0.036f, ax)) *
                         (1.f - ss(0.028f, 0.048f, ry));
        const float nv = std::max(-0.35f, vals[SL_NOSE_W]);
        d[0] += X * nv * nw;
        // Subtle forward cheek glide beside alar base when narrowing so no nostril-cheek trench forms
        if (nv < 0.f) {
            const float alar_side = ss(0.012f, 0.022f, ax) * (1.f - ss(0.024f, 0.038f, ax));
            d[1] += nv * 0.24f * ax * nw * alar_side;
        }
    }
    if (vals[SL_NOSE_L] != 0.f || vals[SL_NOSE_U] != 0.f) {
        // Carry the entire nostril cavity cleanly with the nose tip (wider ry depth,
        // clean lower cutoff above upper lip) so lifting the nose tip never leaves
        // the dark inner nostril wall behind as a hanging shadow.
        const float r = std::sqrt(X * X + (Z - m.tipZ) * (Z - m.tipZ));
        const float tip_l = (1.f - ss(0.006f, 0.026f, r)) *
                            ss(m.subZ - 0.008f, m.subZ - 0.001f, Z) *
                            (1.f - ss(0.024f, 0.042f, ry));
        const float tip_u = (1.f - ss(0.008f, 0.026f, r)) *
                            ss(m.subZ - 0.007f, m.subZ, Z) *
                            (1.f - ss(0.026f, 0.044f, ry));
        d[1] += -vals[SL_NOSE_L] * tip_l;
        if (vals[SL_NOSE_L] < 0.f) {
            // Smooth lower-mid bridge follow-through when shortening nose tip so it NEVER leaves a dorsal hump!
            const float midZ = 0.62f * m.tipZ + 0.38f * m.eyeZ;
            const float hz   = std::max(0.012f, (m.eyeZ - m.tipZ) * 0.55f);
            const float tz   = std::clamp(std::fabs(Z - midZ) / hz, 0.f, 1.f);
            const float bf_z = 0.5f * (1.f + std::cos(tz * 3.14159265f));
            const float bf_x = 1.f - ss(0.009f, 0.026f, ax);
            const float bf_y = 1.f - ss(0.024f, 0.044f, ry);
            d[1] += -vals[SL_NOSE_L] * 0.38f * bf_z * bf_x * bf_y * (1.f - tip_l);
        }
        d[2] += vals[SL_NOSE_U] * tip_u;
    }
    if (vals[SL_NOSE_B] != 0.f || vals[SL_NOSE_BW] != 0.f) {
        const float bw = ss(m.tipZ + 0.005f, m.tipZ + 0.013f, Z) *
                         (1.f - ss(m.eyeZ + 0.004f, m.eyeZ + 0.014f, Z)) *
                         (1.f - ss(0.007f, 0.015f, ax)) *
                         (1.f - ss(0.022f, 0.038f, ry));
        d[1] += -vals[SL_NOSE_B] * bw;
        d[0] += X * vals[SL_NOSE_BW] * bw;
    }

    // Tab 2: Lips & Uniform Lower-Face / Mouth Retraction (ZERO paranasal/cheek dents!)
    if (vals[SL_MOUTH_F] != 0.f) {
        // Moves the ENTIRE lower-face block (paranasal / nasolabial / philtrum / lips / chin)
        // UNIFORMLY as one smooth sheet — NO nose-wing cutout, NO sharp subnasale cliff!
        // Smoothly feathers above the nose toward under-eye, outward across the cheeks to jaw,
        // and downward under the chin. Paired with synchronized 3D teeth retraction.
        const float wz = ss(m.mZ - 0.024f, m.pogZ - 0.002f, Z) *
                         (1.f - ss(m.tipZ - 0.004f, m.eyeZ - 0.002f, Z));
        const float wx = 1.f - ss(0.036f, 0.072f, ax);
        const float wy = 1.f - ss(0.062f, 0.095f, ry);
        const float mw = wz * wx * wy;
        d[1] += -vals[SL_MOUTH_F] * mw;
    }
    if (vals[SL_PHILTRUM_F] != 0.f) {
        // Smooth vermilion-only lip depth micro-adjustment: stays strictly on the lips
        // (well below the paranasal/nose-wing zone so it NEVER creates hollows next to the nose!).
        const float wz = ss(m.mouthZ - 0.016f, m.mouthZ - 0.006f, Z) *
                         (1.f - ss(m.mouthZ + 0.006f, m.mouthZ + 0.016f, Z));
        const float wx = 1.f - ss(0.018f, 0.034f, ax);
        const float wy = 1.f - ss(0.042f, 0.068f, ry);
        const float pw = wz * wx * wy;
        d[1] += -vals[SL_PHILTRUM_F] * pw;
    }
    if (vals[SL_LIP_F] != 0.f || vals[SL_LIP_UP] != 0.f || vals[SL_LIP_LO] != 0.f) {
        const float w = ss(m.mouthZ - 0.018f, m.mouthZ - 0.009f, Z) *
                        (1.f - ss(m.mouthZ + 0.009f, m.mouthZ + 0.018f, Z)) *
                        (1.f - ss(0.018f, 0.030f, ax)) *
                        (1.f - ss(0.016f, 0.032f, ry));
        const float dz = Z - m.mouthZ;
        float lv = vals[SL_LIP_F];
        if (dz > 0.f) lv += vals[SL_LIP_UP] * ss(0.0005f, 0.003f, dz);
        else if (dz < 0.f) lv += vals[SL_LIP_LO] * ss(0.0005f, 0.003f, -dz);
        // Proportional Z scaling around mouthZ guarantees monotonic vertex order
        // (1 + scaleZ > 0.42), completely eliminating lip self-folding/wrinkling at low values.
        const float lv_clamped = std::max(-0.60f, std::min(0.70f, lv));
        const float scaleZ = std::max(-0.55f, lv_clamped * 0.85f);
        d[2] += dz * scaleZ * w;
        // Gentle forward/back volume (much softer when thinning so outer lip never sinks behind inner seam)
        const float y_gain = (lv_clamped < 0.f) ? 0.0042f : 0.0085f;
        const float seam = ss(0.0010f, 0.0045f, std::fabs(dz));
        d[1] += -lv_clamped * y_gain * w * (0.35f + 0.65f * seam);
    }
    if (vals[SL_MOUTH_W] != 0.f) {
        // Wide, gentle feathering + curved cheek-surface glide so narrowing the mouth
        // cleanly narrows the lips without dragging the side cheeks inward into sucked-in hollows.
        const float wz = ss(m.mouthZ - 0.024f, m.mouthZ - 0.009f, Z) *
                         (1.f - ss(m.mouthZ + 0.009f, m.mouthZ + 0.024f, Z));
        const float wy = 1.f - ss(0.028f, 0.054f, ry);
        const float wx = 1.f - ss(0.020f, 0.048f, ax);
        const float w  = wz * wy * wx;
        const float mv = std::max(-0.30f, vals[SL_MOUTH_W]);
        d[0] += X * mv * w;
        if (mv < 0.f) {
            // Slide adjacent curved cheek flesh slightly forward (-Y) as it moves inward along X
            const float corner_glide = ss(0.016f, 0.028f, ax) * (1.f - ss(0.034f, 0.052f, ax));
            d[1] += mv * 0.36f * ax * wz * wy * corner_glide;
        }
    }
    if (vals[SL_MOUTH_SLIT] != 0.f) {
        // Targeted mouth-corner slit / commissure adjuster (|X| = 17.5..32mm, |Z - mouthZ| < 6.5mm):
        // ZERO weight on central lips (|X| < 17mm) and ZERO inward drag on outer cheeks (|X| > 33mm)!
        const float sv = std::clamp(vals[SL_MOUTH_SLIT], -0.50f, 0.50f);
        const float wz = 1.f - ss(0.0018f, 0.0068f, std::fabs(Z - m.mouthZ));
        const float wy = 1.f - ss(0.044f, 0.056f, ry);
        const float wx_slit = ss(0.0170f, 0.0215f, ax) * (1.f - ss(0.0285f, 0.0335f, ax));
        const float w_slit  = wz * wy * wx_slit;
        if (w_slit > 1e-4f) {
            if (sv < 0.f) {
                // 1) Bring recessed dark corner-slit groove vertices forward (-Y) flush toward the smooth outer cheek plane
                //    (erases/shortens the dark corner shadow line WITHOUT pulling surrounding cheek skin sideways!)
                const float ry_surf = 0.0205f + std::max(0.f, ax - 0.018f) * 0.68f;
                const float recess  = std::max(0.f, ry - ry_surf);
                d[1] += -recess * (-sv) * 1.10f * w_slit;
                // 2) Subtle localized corner-tip tuck inward with forward arc glide (no dimple / no lip distortion)
                const float wx_tip = ss(0.0190f, 0.0230f, ax) * (1.f - ss(0.0275f, 0.0315f, ax));
                const float w_tip  = wz * wy * wx_tip;
                d[0] += sx * sv * 0.0080f * w_tip;
                d[1] += sv * 0.0028f * w_tip;
            } else {
                // Extend corner slit outward smoothly along the curved facial arc + slightly deepen commissure (+Y)
                const float wx_tip = ss(0.0185f, 0.0225f, ax) * (1.f - ss(0.0285f, 0.0335f, ax));
                const float w_tip  = wz * wy * wx_tip;
                d[0] += sx * sv * 0.0095f * w_tip;
                d[1] += sv * 0.0050f * w_tip;
            }
        }
    }
    if (vals[SL_MOUTH_SMILE] != 0.f) {
        const float w = ss(m.mouthZ - 0.014f, m.mouthZ - 0.004f, Z) *
                        (1.f - ss(m.mouthZ + 0.006f, m.mouthZ + 0.016f, Z)) *
                        ss(0.014f, 0.024f, ax) * (1.f - ss(0.032f, 0.044f, ax)) *
                        (1.f - ss(0.028f, 0.048f, ry));
        d[2] += vals[SL_MOUTH_SMILE] * w;
    }

    // Tab 3: Jaw & Chin
    if (vals[SL_FACE_SLIM] != 0.f) {
        const float fw = ss(m.mZ - 0.022f, m.pogZ + 0.004f, Z) *
                         (1.f - ss(m.eyeZ - 0.004f, m.browZ + 0.012f, Z)) *
                         ss(0.024f, 0.056f, ax) * jy * jw;
        d[0] += X * vals[SL_FACE_SLIM] * fw;
        if (vals[SL_FACE_SLIM] < 0.f) {
            // Keep lower cheek gently contoured along facial curve instead of hollowing inward
            const float mid_cheek = ss(m.pogZ, m.mouthZ + 0.010f, Z) *
                                    (1.f - ss(m.tipZ, m.eyeZ, Z)) *
                                    ss(0.028f, 0.048f, ax) * (1.f - ss(0.062f, 0.082f, ax));
            d[1] += vals[SL_FACE_SLIM] * 0.14f * ax * fw * mid_cheek;
        }
    }
    if (vals[SL_JAW_W] != 0.f || vals[SL_JAW_S] != 0.f || vals[SL_JAW_U] != 0.f) {
        const float jz = ss(m.mZ - 0.032f, m.mZ + 0.002f, Z) * (1.f - ss(m.mouthZ - 0.006f, m.mouthZ + 0.036f, Z));
        if (vals[SL_JAW_W] != 0.f) {
            // Proportional X scaling with smooth outer feathering (no hard step next to chin)
            const float jaw_x = ss(0.018f, 0.054f, ax);
            d[0] += (X / 0.055f) * (vals[SL_JAW_W] * jw) * jz * jy * jaw_x;
        }
        if (vals[SL_JAW_S] != 0.f) {
            const float w = (vals[SL_JAW_S] * jw) * jz * jy;
            d[0] += w * X;
            d[1] += w * (Y - (m.tipY + 0.06f));
            d[2] += w * (Z - m.mouthZ);
        }
        if (vals[SL_JAW_U] != 0.f)
            d[2] += -(vals[SL_JAW_U] * jw) * (1.f - ss(m.mZ + 0.005f, m.mouthZ - 0.004f, Z)) *
                    ss(m.mZ - 0.035f, m.mZ - 0.005f, Z) * jy;
    }
    if (vals[SL_CHIN_F] != 0.f || vals[SL_CHIN_W] != 0.f || vals[SL_CHIN_U] != 0.f) {
        const float chin_z = ss(m.mZ - 0.032f, m.mZ - 0.004f, Z) *
                             (1.f - ss(m.pogZ + 0.004f, m.mouthZ - 0.005f, Z));
        const float chin_y = 1.f - ss(0.060f, 0.095f, ry);
        const float chin   = chin_z * (1.f - ss(0.022f, 0.044f, ax)) * chin_y * jw;
        const float chin_w = chin_z * (1.f - ss(0.016f, 0.054f, ax)) * chin_y * jw;
        d[1] += -vals[SL_CHIN_F] * chin;
        d[0] += X * vals[SL_CHIN_W] * chin_w;
        if (vals[SL_CHIN_W] < 0.f) {
            const float side_chin = ss(0.014f, 0.028f, ax) * (1.f - ss(0.034f, 0.054f, ax));
            d[1] += vals[SL_CHIN_W] * 0.25f * ax * chin_z * chin_y * side_chin * jw;
        }
        d[2] += vals[SL_CHIN_U] * chin;
    }

    // Tab 4: Brow, Outer Eye & Forehead
    if (vals[SL_FOREHEAD_F] != 0.f) {
        const float fw = ss(m.browZ + 0.002f, m.browZ + 0.016f, Z) *
                         (1.f - ss(m.foreZ + 0.018f, m.foreZ + 0.040f, Z)) *
                         (1.f - ss(0.038f, 0.062f, ax)) *
                         (1.f - ss(0.055f, 0.090f, ry));
        d[1] += -vals[SL_FOREHEAD_F] * fw;
    }
    if (vals[SL_BROW_F] != 0.f || vals[SL_BROW_U] != 0.f) {
        const float br = ss(m.eyeZ + 0.006f, m.browZ - 0.004f, Z) *
                         (1.f - ss(m.browZ + 0.008f, m.browZ + 0.020f, Z)) *
                         (1.f - ss(0.042f, 0.062f, ax)) *
                         (1.f - ss(0.045f, 0.075f, ry));
        d[1] += -vals[SL_BROW_F] * br;
        d[2] += vals[SL_BROW_U] * br;
    }
    if (vals[SL_EYE_TILT] != 0.f) {
        const float et = ss(m.eyeZ - 0.010f, m.eyeZ, Z) *
                         (1.f - ss(m.browZ + 0.004f, m.browZ + 0.018f, Z)) *
                         ss(0.030f, 0.042f, ax) * (1.f - ss(0.054f, 0.070f, ax)) *
                         (1.f - ss(0.055f, 0.085f, ry));
        d[2] += vals[SL_EYE_TILT] * et;
    }
    if (vals[SL_TEMPLE_F] != 0.f) {
        const float tw = ss(m.eyeZ - 0.004f, m.browZ - 0.004f, Z) *
                         (1.f - ss(m.foreZ + 0.006f, m.foreZ + 0.025f, Z)) *
                         ss(0.044f, 0.056f, ax) * (1.f - ss(0.072f, 0.088f, ax)) *
                         (1.f - ss(0.075f, 0.105f, ry));
        d[0] += sx * vals[SL_TEMPLE_F] * tw;
        d[1] += -0.35f * vals[SL_TEMPLE_F] * tw;
    }
}

// ---- Global State & INI Slots ------------------------------------------------------------------

std::mutex g_state_mutex;
float g_vals[SL_COUNT]{};
int g_active_slot = 1;
int g_committed_slot = 0;
bool g_unsaved_changes = false;
bool g_lang_en = false;
struct TeethMesh {
    uintptr_t at = 0;
    uint64_t  sig = 0;
    uint64_t  nrm8 = 0;
    uint32_t  n = 0;
    float     orig_base[3]{}; // [0]=X, [1]=Y, [2]=Z in Lucia's head coords
    float     cur_y = 0.f;
};

std::vector<HeadMesh>  g_heads;
std::vector<TeethMesh> g_teeth;

// Permanent per-LOD first-capture vanilla baselines (LOD0=8983, LOD1=2958, LOD2=1680)!
// Prevents double/triple-application when vodka-continued / RAGE copies or relocates
// an ALREADY-MODIFIED vertex buffer to a new GPU address (e.g., after sleeping or character swap).
struct VanillaHeadBaseline {
    uint32_t n = 0;
    float base[3]{};
    float step[3]{};
    std::vector<uint64_t> orig;
    std::vector<double>   P;
};
std::vector<VanillaHeadBaseline> g_vanilla_heads;
std::atomic<bool> g_dirty{false};
std::atomic<bool> g_rescan_req{false};
std::atomic<uint64_t> g_last_scan_ms{0};

void section_for_slot(int slot, wchar_t* out, size_t cap)
{
    if (slot == 1) wcscpy(out, L"Slot1");
    else if (slot == 2) wcscpy(out, L"Slot2");
    else wcscpy(out, L"Slot3");
}

void sync_appearance_targets_from_vals(bool force = false)
{
    float st = 0, sw = 0, bs = 0, bh = 0, bl = 0, eh = 0, el = 0;
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        st = g_vals[SL_SKIN_TONE];
        sw = g_vals[SL_SKIN_WARMTH];
        bs = g_vals[SL_BROW_STYLE];
        bh = g_vals[SL_BROW_HUE];
        bl = g_vals[SL_BROW_LIGHT];
        eh = g_vals[SL_EYE_HUE];
        el = g_vals[SL_EYE_LIGHT];
    }
    const int nst = std::clamp(static_cast<int>(std::lround(st * 100.f)), -100, 100);
    const int nsw = std::clamp(static_cast<int>(std::lround(sw * 100.f)), -100, 100);
    const int nbs = std::clamp(static_cast<int>(std::lround(bs)), 0, 11);
    const int neh = std::clamp(static_cast<int>(std::lround(eh)), 0, 360);
    // Always exchange BOTH atomics before checking (avoid || short-circuit skipping skin_warmth!)
    const int prev_st = g_want_skin_tone.exchange(nst, std::memory_order_relaxed);
    const int prev_sw = g_want_skin_warm.exchange(nsw, std::memory_order_relaxed);
    if (force || prev_st != nst || prev_sw != nsw) {
        if (force) {
            g_skin_force_refresh.store(true, std::memory_order_relaxed);
            g_skin_retry_left.store(6, std::memory_order_relaxed);
        }
        g_skin_dirty.store(true, std::memory_order_relaxed);
    }
    const float prev_bh = g_want_brow_hue.exchange(bh, std::memory_order_relaxed);
    const float prev_bl = g_want_brow_light.exchange(bl, std::memory_order_relaxed);
    if (force || prev_bh != bh || prev_bl != bl) {
        if (force) g_brow_force_refresh.store(true, std::memory_order_relaxed);
        g_brow_dirty.store(true, std::memory_order_relaxed);
    }
    mirror_unlock::request_lucia_brow_style(nbs);
    d3d12_tex_swap::set_eye_appearance(neh, el);
}

bool load_slot_from_ini(int slot)
{
    wchar_t sec[32]{}, probe[32]{};
    section_for_slot(slot, sec, 32);
    GetPrivateProfileStringW(sec, L"cheek_s", L"__MISSING__", probe, 32, g_ini_path);
    const wchar_t* use_sec = sec;
    if (wcscmp(probe, L"__MISSING__") == 0) {
        if (slot == 1) {
            GetPrivateProfileStringW(L"LuciaFace", L"cheek_s", L"__MISSING__", probe, 32, g_ini_path);
            if (wcscmp(probe, L"__MISSING__") != 0) use_sec = L"LuciaFace";
            else return false;
        } else {
            return false;
        }
    }
    float st = 0.f, sw = 0.f, bh = 0.f, bl = 0.f;
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        for (int i = 0; i < SL_COUNT; ++i) {
            wchar_t key[64]{}, buf[64]{};
            MultiByteToWideChar(CP_UTF8, 0, kSliders[i].key, -1, key, 64);
            GetPrivateProfileStringW(use_sec, key, L"0", buf, 64, g_ini_path);
            g_vals[i] = std::clamp(static_cast<float>(_wtof(buf)), kSliders[i].lo, kSliders[i].hi);
        }
        wchar_t fname_buf[128]{};
        GetPrivateProfileStringW(use_sec, L"custom_face_name", L"", fname_buf, 128, g_ini_path);
        int resolved = 0;
        if (fname_buf[0]) {
            for (size_t fi = 0; fi < g_custom_morphs.size(); ++fi) {
                if (_wcsicmp(g_custom_morphs[fi].name.c_str(), fname_buf) == 0) {
                    resolved = static_cast<int>(fi + 1);
                    break;
                }
            }
        } else if (g_vals[SL_CUSTOM_MORPH] > 0.005f && !g_custom_morphs.empty()) {
            resolved = 1;
        }
        g_vals[SL_CUSTOM_FACE_SEL] = static_cast<float>(resolved);
        g_active_slot = slot;
        st = g_vals[SL_SKIN_TONE];
        sw = g_vals[SL_SKIN_WARMTH];
        bh = g_vals[SL_BROW_HUE];
        bl = g_vals[SL_BROW_LIGHT];
    }
    g_dirty.store(true, std::memory_order_relaxed);
    sync_appearance_targets_from_vals(true);
    sync_custom_face_skin_for_sel(static_cast<int>(std::lround(g_vals[SL_CUSTOM_FACE_SEL])));
    logf("Loaded slot %d (tone=%d warm=%d brow_hue=%.0f brow_light=%.2f)",
         slot, static_cast<int>(std::lround(st * 100.f)), static_cast<int>(std::lround(sw * 100.f)), bh, bl);
    return true;
}

void save_slot_to_ini(int slot)
{
    float snap[SL_COUNT]{};
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        std::memcpy(snap, g_vals, sizeof(snap));
        g_active_slot = slot;
    }
    wchar_t sec[32]{}, sbuf[16]{};
    section_for_slot(slot, sec, 32);
    swprintf(sbuf, 16, L"%d", slot);
    WritePrivateProfileStringW(L"General", L"ActiveSlot", sbuf, g_ini_path);
    WritePrivateProfileStringW(L"General", L"Lang", g_lang_en ? L"en" : L"zh", g_ini_path);
    for (int i = 0; i < SL_COUNT; ++i) {
        wchar_t key[64]{}, buf[64]{};
        MultiByteToWideChar(CP_UTF8, 0, kSliders[i].key, -1, key, 64);
        swprintf(buf, 64, L"%.5f", snap[i]);
        WritePrivateProfileStringW(sec, key, buf, g_ini_path);
    }
    const int fsel = static_cast<int>(std::lround(snap[SL_CUSTOM_FACE_SEL]));
    const wchar_t* fname = (fsel >= 1 && fsel <= static_cast<int>(g_custom_morphs.size()))
                           ? g_custom_morphs[fsel - 1].name.c_str() : L"";
    WritePrivateProfileStringW(sec, L"custom_face_name", fname, g_ini_path);
    logf("Saved & locked slot %d", slot);
}

// ---- Customizable Hotkeys (Keyboard + Gamepad Combo, saved in LuciaFaceSculpt.ini) -------------

int  g_toggle_vk    = VK_F6;
WORD g_toggle_pad_a = XINPUT_GAMEPAD_RIGHT_SHOULDER;
WORD g_toggle_pad_b = XINPUT_GAMEPAD_DPAD_DOWN;
bool g_rebind_listening = false;
bool g_rebind_wait_release = false;

struct NamedVk { const wchar_t* name; int vk; };
constexpr NamedVk kNamedVks[] = {
    {L"F1", VK_F1}, {L"F2", VK_F2}, {L"F3", VK_F3}, {L"F4", VK_F4},
    {L"F5", VK_F5}, {L"F6", VK_F6}, {L"F7", VK_F7}, {L"F8", VK_F8},
    {L"F9", VK_F9}, {L"F10", VK_F10}, {L"F11", VK_F11}, {L"F12", VK_F12},
    {L"Insert", VK_INSERT}, {L"Ins", VK_INSERT},
    {L"Delete", VK_DELETE}, {L"Del", VK_DELETE},
    {L"Home", VK_HOME}, {L"End", VK_END},
    {L"PageUp", VK_PRIOR}, {L"PgUp", VK_PRIOR},
    {L"PageDown", VK_NEXT}, {L"PgDn", VK_NEXT},
    {L"Pause", VK_PAUSE}, {L"ScrollLock", VK_SCROLL},
    {L"Numpad0", VK_NUMPAD0}, {L"Numpad1", VK_NUMPAD1}, {L"Numpad2", VK_NUMPAD2},
    {L"Numpad3", VK_NUMPAD3}, {L"Numpad4", VK_NUMPAD4}, {L"Numpad5", VK_NUMPAD5},
    {L"Numpad6", VK_NUMPAD6}, {L"Numpad7", VK_NUMPAD7}, {L"Numpad8", VK_NUMPAD8},
    {L"Numpad9", VK_NUMPAD9},
};

struct NamedPadBtn { const wchar_t* name; const wchar_t* sym; WORD mask; };
constexpr NamedPadBtn kNamedPadBtns[] = {
    {L"RB",    L"RB",    XINPUT_GAMEPAD_RIGHT_SHOULDER},
    {L"LB",    L"LB",    XINPUT_GAMEPAD_LEFT_SHOULDER},
    {L"Up",    L"↑",     XINPUT_GAMEPAD_DPAD_UP},
    {L"Down",  L"↓",     XINPUT_GAMEPAD_DPAD_DOWN},
    {L"Left",  L"←",     XINPUT_GAMEPAD_DPAD_LEFT},
    {L"Right", L"→",     XINPUT_GAMEPAD_DPAD_RIGHT},
    {L"LS",    L"LS",    XINPUT_GAMEPAD_LEFT_THUMB},
    {L"RS",    L"RS",    XINPUT_GAMEPAD_RIGHT_THUMB},
    {L"Back",  L"Back",  XINPUT_GAMEPAD_BACK},
    {L"View",  L"Back",  XINPUT_GAMEPAD_BACK},
    {L"Start", L"Start", XINPUT_GAMEPAD_START},
    {L"A",     L"A",     XINPUT_GAMEPAD_A},
    {L"B",     L"B",     XINPUT_GAMEPAD_B},
    {L"X",     L"X",     XINPUT_GAMEPAD_X},
    {L"Y",     L"Y",     XINPUT_GAMEPAD_Y},
};

std::wstring trim_ws(const std::wstring& s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t')) ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t')) --b;
    return s.substr(a, b - a);
}

int parse_vk_name(const wchar_t* raw)
{
    std::wstring s = trim_ws(raw ? raw : L"");
    if (s.empty() || _wcsicmp(s.c_str(), L"None") == 0 || _wcsicmp(s.c_str(), L"Off") == 0)
        return 0;
    for (const auto& kv : kNamedVks) {
        if (_wcsicmp(s.c_str(), kv.name) == 0) return kv.vk;
    }
    if (s.size() == 1) {
        wchar_t ch = s[0];
        if (ch >= L'a' && ch <= L'z') ch = static_cast<wchar_t>(ch - L'a' + L'A');
        if ((ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9'))
            return static_cast<int>(ch);
    }
    if (s.size() > 2 && s[0] == L'0' && (s[1] == L'x' || s[1] == L'X')) {
        unsigned long v = wcstoul(s.c_str(), nullptr, 16);
        if (v >= 1 && v <= 0xFE) return static_cast<int>(v);
    }
    return VK_F6;
}

std::wstring vk_to_name(int vk)
{
    if (vk <= 0) return L"None";
    for (const auto& kv : kNamedVks) {
        if (kv.vk == vk) return kv.name;
    }
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))
        return std::wstring(1, static_cast<wchar_t>(vk));
    wchar_t buf[16]{};
    swprintf(buf, 16, L"0x%02X", vk & 0xFF);
    return buf;
}

WORD parse_pad_btn_name(const std::wstring& tok)
{
    std::wstring s = trim_ws(tok);
    for (const auto& b : kNamedPadBtns) {
        if (_wcsicmp(s.c_str(), b.name) == 0) return b.mask;
    }
    return 0;
}

const wchar_t* pad_btn_name(WORD mask, bool use_sym)
{
    for (const auto& b : kNamedPadBtns) {
        if (b.mask == mask) return use_sym ? b.sym : b.name;
    }
    return L"";
}

void parse_pad_combo(const wchar_t* raw, WORD& out_a, WORD& out_b)
{
    std::wstring s = trim_ws(raw ? raw : L"");
    if (s.empty() || _wcsicmp(s.c_str(), L"None") == 0 || _wcsicmp(s.c_str(), L"Off") == 0) {
        out_a = 0; out_b = 0;
        return;
    }
    const size_t plus = s.find(L'+');
    if (plus == std::wstring::npos) {
        out_a = XINPUT_GAMEPAD_RIGHT_SHOULDER;
        out_b = XINPUT_GAMEPAD_DPAD_DOWN;
        return;
    }
    const WORD a = parse_pad_btn_name(s.substr(0, plus));
    const WORD b = parse_pad_btn_name(s.substr(plus + 1));
    if (a && b && a != b) {
        out_a = a; out_b = b;
    } else {
        out_a = XINPUT_GAMEPAD_RIGHT_SHOULDER;
        out_b = XINPUT_GAMEPAD_DPAD_DOWN;
    }
}

std::wstring format_pad_combo(bool use_sym)
{
    if (!g_toggle_pad_a || !g_toggle_pad_b) return L"Off";
    return std::wstring(pad_btn_name(g_toggle_pad_a, use_sym)) + L"+" + pad_btn_name(g_toggle_pad_b, use_sym);
}

std::wstring format_hotkey_pill()
{
    const std::wstring kb = g_toggle_vk ? vk_to_name(g_toggle_vk) : L"Off";
    const std::wstring gp = format_pad_combo(true);
    return kb + L" / " + gp;
}

void save_hotkeys_to_ini()
{
    const std::wstring kb = vk_to_name(g_toggle_vk);
    const std::wstring gp = (g_toggle_pad_a && g_toggle_pad_b) ? format_pad_combo(false) : L"None";
    WritePrivateProfileStringW(L"General", L"ToggleKey", kb.c_str(), g_ini_path);
    WritePrivateProfileStringW(L"General", L"ToggleGamepad", gp.c_str(), g_ini_path);
}

void load_hotkeys_from_ini()
{
    wchar_t kb_buf[32]{}, gp_buf[32]{};
    GetPrivateProfileStringW(L"General", L"ToggleKey", L"__DEF__", kb_buf, 32, g_ini_path);
    GetPrivateProfileStringW(L"General", L"ToggleGamepad", L"__DEF__", gp_buf, 32, g_ini_path);
    bool write_defaults = false;
    if (wcscmp(kb_buf, L"__DEF__") == 0) {
        g_toggle_vk = VK_F6;
        write_defaults = true;
    } else {
        g_toggle_vk = parse_vk_name(kb_buf);
    }
    if (wcscmp(gp_buf, L"__DEF__") == 0) {
        g_toggle_pad_a = XINPUT_GAMEPAD_RIGHT_SHOULDER;
        g_toggle_pad_b = XINPUT_GAMEPAD_DPAD_DOWN;
        write_defaults = true;
    } else {
        parse_pad_combo(gp_buf, g_toggle_pad_a, g_toggle_pad_b);
    }
    if (write_defaults) save_hotkeys_to_ini();
    char kb_u8[32]{}, gp_u8[32]{};
    const std::wstring kbs = vk_to_name(g_toggle_vk);
    const std::wstring gps = (g_toggle_pad_a && g_toggle_pad_b) ? format_pad_combo(false) : L"None";
    WideCharToMultiByte(CP_UTF8, 0, kbs.c_str(), -1, kb_u8, sizeof(kb_u8), nullptr, nullptr);
    WideCharToMultiByte(CP_UTF8, 0, gps.c_str(), -1, gp_u8, sizeof(gp_u8), nullptr, nullptr);
    logf("Hotkeys loaded: ToggleKey=%s ToggleGamepad=%s", kb_u8, gp_u8);
}

// ---- Live Studio State & Initialization ---------------------------------------------------------

HWND g_hwnd = nullptr;
std::atomic<bool> g_static_baked_mode{false};
std::atomic<bool> g_live_edit_active{true};

void activate_live_edit_mode(bool need_head = true, bool need_tex = true)
{
    const bool was_live = g_live_edit_active.exchange(true, std::memory_order_acq_rel);
    if (need_tex) d3d12_tex_swap::set_passive_capture_only(false);
    if (!was_live) {
        logf("Entering Live Edit mode (head=%d tex=%d)", need_head ? 1 : 0, need_tex ? 1 : 0);
        if (need_head) g_rescan_req.store(true, std::memory_order_relaxed);
    }
    if (need_head) {
        g_dirty.store(true, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(g_state_mutex);
        if (g_heads.empty()) g_rescan_req.store(true, std::memory_order_relaxed);
    }
}

void set_toast(const wchar_t* msg, bool warn);

void load_initial_ini()
{
    load_all_custom_face_morphs();
    load_hotkeys_from_ini();
    wchar_t lang[16]{};
    GetPrivateProfileStringW(L"General", L"Lang", L"zh", lang, 16, g_ini_path);
    g_lang_en = (_wcsicmp(lang, L"en") == 0);
    int slot = GetPrivateProfileIntW(L"General", L"ActiveSlot", 1, g_ini_path);
    if (slot < 1 || slot > 3) slot = 1;
    if (load_slot_from_ini(slot)) {
        g_committed_slot = slot;
    } else {
        g_active_slot = slot;
        g_committed_slot = 0;
    }
    g_unsaved_changes = false;

    g_static_baked_mode.store(false, std::memory_order_relaxed);
    g_live_edit_active.store(true, std::memory_order_release);
    d3d12_tex_swap::set_passive_capture_only(false);
    logf("Instant Zero-Bake Channel active for Slot %d (0ms all-LOD 1024/512/256/128 + event-driven 3D head)", slot);
}

bool any_nonzero(const float v[SL_COUNT])
{
    for (int i = 0; i < SL_SKIN_TONE; ++i)
        if (std::fabs(v[i]) > 1e-6f) return true;
    return false;
}

void apply_to_head_locked(HeadMesh& h, const float vals[SL_COUNT])
{
    if (!h.lm.valid) return;
    if (h.applied) {
        if (!head_holds(h, h.cur)) { h.at = 0; return; }
    } else if (!head_still_valid(h)) {
        h.at = 0;
        return;
    }
    std::vector<uint64_t> next(h.n);
    if (!any_nonzero(vals)) {
        next = h.orig;
    } else {
        const int face_sel = static_cast<int>(std::lround(vals[SL_CUSTOM_FACE_SEL]));
        const float morph_w = vals[SL_CUSTOM_MORPH];
        const bool has_morph = (face_sel >= 1 && face_sel <= static_cast<int>(h.morph_deltas.size()) &&
                                std::fabs(morph_w) > 1e-6f &&
                                h.morph_deltas[face_sel - 1].size() == size_t(h.n) * 3);
        const float* active_md = has_morph ? h.morph_deltas[face_sel - 1].data() : nullptr;
        std::vector<float> sd(size_t(h.n) * 3, 0.f);
        for (uint32_t i = 0; i < h.n; ++i) {
            const float p[3] = {
                static_cast<float>(h.P[3 * i + 0]),
                static_cast<float>(h.P[3 * i + 1]),
                static_cast<float>(h.P[3 * i + 2])
            };
            eval_sliders(vals, p, h.lm, &sd[size_t(i) * 3]);
        }
        // 3 passes of seam-safe spatial Laplacian smoothing on slider deltas (<0.15 ms)
        // Guarantees C2-smooth anatomical transitions across stacked sliders with zero pinching/creases.
        if (h.nb_cnt.size() == h.n && h.nb.size() == size_t(h.n) * 6) {
            std::vector<float> tmp(size_t(h.n) * 3, 0.f);
            constexpr float kLam = 0.45f;
            for (int pass = 0; pass < 3; ++pass) {
                for (uint32_t i = 0; i < h.n; ++i) {
                    const uint8_t cnt = h.nb_cnt[i];
                    const float x0 = sd[3 * i + 0], y0 = sd[3 * i + 1], z0 = sd[3 * i + 2];
                    if (cnt == 0) {
                        tmp[3 * i + 0] = x0; tmp[3 * i + 1] = y0; tmp[3 * i + 2] = z0;
                        continue;
                    }
                    float ax = 0.f, ay = 0.f, az = 0.f;
                    const uint32_t* nbs = &h.nb[size_t(i) * 6];
                    for (uint8_t k = 0; k < cnt; ++k) {
                        const uint32_t j = nbs[k];
                        ax += sd[3 * j + 0]; ay += sd[3 * j + 1]; az += sd[3 * j + 2];
                    }
                    const float inv = 1.f / float(cnt);
                    tmp[3 * i + 0] = x0 + kLam * (ax * inv - x0);
                    tmp[3 * i + 1] = y0 + kLam * (ay * inv - y0);
                    tmp[3 * i + 2] = z0 + kLam * (az * inv - z0);
                }
                sd.swap(tmp);
            }
        }
        for (uint32_t i = 0; i < h.n; ++i) {
            double dx = sd[3 * i + 0], dy = sd[3 * i + 1], dz = sd[3 * i + 2];
            if (has_morph) {
                dx += double(morph_w) * active_md[3 * i + 0];
                dy += double(morph_w) * active_md[3 * i + 1];
                dz += double(morph_w) * active_md[3 * i + 2];
            }
            next[i] = fm_encode(h, h.P[3 * i + 0] + dx, h.P[3 * i + 1] + dy, h.P[3 * i + 2] + dz);
        }
    }
    if (safe_write(h.at + 0x80, next.data(), size_t(h.n) * 8)) {
        h.cur = std::move(next);
        h.applied = any_nonzero(vals);
        gpu_refresh::refresh_range(h.at, 0x80 + size_t(h.n) * 8);
    }
}

bool parse_teeth_hdr(uintptr_t at, const uint8_t* b, uint64_t& out_sig, uint32_t& out_n, float out_base[3], uint64_t& out_nrm8)
{
    uint64_t sig = 0;
    std::memcpy(&sig, b, 8);
    if (sig != kTeethSigL0 && sig != kTeethSigL1) return false;
    std::memcpy(out_base, b + 0x60, 12);
    if (!(out_base[1] > -0.16f && out_base[1] < -0.06f && out_base[2] > 0.45f && out_base[2] < 0.60f))
        return false;
    uint32_t mn = 0xFFFFFFFFu;
    for (int s = 1; s < 23; ++s) {
        uint32_t v = 0;
        std::memcpy(&v, b + s * 4, 4);
        const uint32_t off = (v >> 8) * 2;
        if (v && s * 4 < 0x5C && off > 0x80 && off < mn) mn = off;
    }
    if (mn == 0xFFFFFFFFu) return false;
    out_n = (mn - 0x80) / 8;
    const uint32_t expect_n = (sig == kTeethSigL0) ? 3628u : 1359u;
    if (out_n != expect_n) return false;
    uint32_t v2 = 0;
    std::memcpy(&v2, b + 8, 4);
    const uint32_t noff = (v2 >> 8) * 2;
    out_nrm8 = 0;
    if (!safe_read(at + noff, &out_nrm8, 8)) return false;
    const uint64_t expect_nrm = (sig == kTeethSigL0) ? kTeethNrmL0 : kTeethNrmL1;
    if (out_nrm8 != expect_nrm) return false;
    out_sig = sig;
    return true;
}

bool teeth_still_valid(const TeethMesh& t)
{
    if (!t.at) return false;
    uint8_t hdr[0x80]{};
    if (!safe_read(t.at, hdr, sizeof(hdr))) return false;
    uint64_t sig = 0, nrm8 = 0;
    uint32_t n = 0;
    float base[3]{};
    return parse_teeth_hdr(t.at, hdr, sig, n, base, nrm8) && sig == t.sig && n == t.n;
}

void apply_one_teeth_locked(TeethMesh& t, const float vals[SL_COUNT])
{
    if (!teeth_still_valid(t)) {
        t.at = 0;
        return;
    }
    // Shift entire 3D teeth/gums/oral-cavity mesh along +Y (backward) in lockstep with
    // SL_MOUTH_F and SL_PHILTRUM_F so teeth NEVER clip through retracted lips!
    float dy = 0.f;
    const float mf = vals[SL_MOUTH_F];
    const float pf = vals[SL_PHILTRUM_F];
    dy += (mf < 0.f) ? (-mf * 1.05f) : (-mf * 0.85f);
    dy += (pf < 0.f) ? (-pf * 0.72f) : (-pf * 0.55f);
    // Clamp to safe anatomical range (-10mm forward .. +22mm back)
    dy = std::clamp(dy, -0.010f, 0.022f);
    const float want_y = t.orig_base[1] + dy;
    if (std::fabs(want_y - t.cur_y) < 1e-6f) return;
    if (safe_write(t.at + 0x64, &want_y, 4)) {
        t.cur_y = want_y;
        gpu_refresh::refresh_range(t.at, 0x80);
    }
}

void scan_lucia_heads()
{
    const HANDLE me = GetCurrentProcess();
    uintptr_t a = 0x10000;
    MEMORY_BASIC_INFORMATION mbi{};
    std::vector<uintptr_t> found_addrs;
    std::vector<uintptr_t> found_teeth;

    while (VirtualQuery(reinterpret_cast<void*>(a), &mbi, sizeof(mbi)) == sizeof(mbi) && found_addrs.size() < 32) {
        const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const uintptr_t end = base + mbi.RegionSize;
        const bool ok = mbi.State == MEM_COMMIT &&
                        !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
                        (mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE));
        if (ok) {
            for (uintptr_t p = (base + 0xFFFF) & ~uintptr_t(0xFFFF); p + 0x80 <= end; p += 0x10000) {
                uint64_t sig = 0;
                SIZE_T got = 0;
                if (!ReadProcessMemory(me, reinterpret_cast<const void*>(p), &sig, 8, &got) || got != 8)
                    continue;
                if (is_lucia_head_sig(sig)) {
                    uint8_t hdr[0x80]{};
                    if (!safe_read(p, hdr, sizeof(hdr))) continue;
                    uint32_t n = 0;
                    float b[3]{}, st[3]{};
                    uint64_t nrm8 = 0;
                    if (parse_head_hdr(p, hdr, n, b, st, nrm8) && is_lucia_nrm(nrm8))
                        found_addrs.push_back(p);
                } else if ((sig == kTeethSigL0 || sig == kTeethSigL1) && found_teeth.size() < 16) {
                    uint8_t hdr[0x80]{};
                    if (!safe_read(p, hdr, sizeof(hdr))) continue;
                    uint64_t tsig = 0, tnrm = 0;
                    uint32_t tn = 0;
                    float tb[3]{};
                    if (parse_teeth_hdr(p, hdr, tsig, tn, tb, tnrm))
                        found_teeth.push_back(p);
                }
            }
        }
        if (end <= a) break;
        a = end;
    }

    // Direct 16-byte scan right after every found LOD1 buffer (512 KB window, < 0.2 ms):
    // In player_story000_00_head_fr1_lat_000_m.zdd, LOD2 (1680 verts) lives right after LOD1 at +0x4B230 (non-64KB aligned!).
    {
        std::vector<uintptr_t> extra_lod2;
        std::vector<uint8_t> win(512u * 1024u);
        for (uintptr_t addr : found_addrs) {
            uint64_t sig0 = 0;
            if (!safe_read(addr, &sig0, 8) || sig0 != kFmSigL1) continue;
            SIZE_T got = 0;
            if (!ReadProcessMemory(me, reinterpret_cast<LPCVOID>(addr + 0x1000), win.data(), win.size(), &got) || got < 0x100)
                continue;
            for (size_t off = 0; off + 0x80 <= got; off += 16) {
                uint64_t q = 0;
                std::memcpy(&q, win.data() + off, 8);
                if (q != kFmSigL2) continue;
                const uintptr_t p = addr + 0x1000 + off;
                uint32_t n = 0; float b[3]{}, st[3]{}; uint64_t nrm8 = 0;
                if (parse_head_hdr(p, win.data() + off, n, b, st, nrm8) && is_lucia_nrm(nrm8)) {
                    if (std::find(found_addrs.begin(), found_addrs.end(), p) == found_addrs.end())
                        extra_lod2.push_back(p);
                }
            }
        }
        for (uintptr_t p : extra_lod2) found_addrs.push_back(p);
    }

    // Fast 16-byte stride chunk scan in +/- 128 MB around the first head buffer (takes ~15 ms)
    // whenever LOD2, LOD3 (+lo.zdd, often non-4KB aligned e.g. +0x930!), or teeth are still missing!
    bool has_lod2 = false, has_lod3 = false;
    for (uintptr_t addr : found_addrs) {
        uint64_t s = 0;
        if (safe_read(addr, &s, 8)) {
            if (s == kFmSigL2) has_lod2 = true;
            if (s == kFmSigL3) has_lod3 = true;
        }
    }
    if ((found_teeth.empty() || !has_lod2 || !has_lod3) && !found_addrs.empty()) {
        const uintptr_t h0 = found_addrs[0];
        const uintptr_t lo = (h0 > (128u << 20)) ? (h0 - (128u << 20)) : 0x10000;
        const uintptr_t hi = h0 + (128u << 20);
        constexpr size_t kScanChunk = 4u * 1024u * 1024u;
        std::vector<uint8_t> chunk(kScanChunk + 0x80);
        uintptr_t cur = lo;
        while (cur < hi && VirtualQuery(reinterpret_cast<void*>(cur), &mbi, sizeof(mbi)) == sizeof(mbi) && found_addrs.size() < 32) {
            const uintptr_t rb = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
            const uintptr_t re = std::min(hi, rb + mbi.RegionSize);
            const bool ok = mbi.State == MEM_COMMIT &&
                            !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
                            (mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE));
            if (ok) {
                const uintptr_t rstart = std::max(lo, rb);
                for (uintptr_t pos = rstart; pos + 0x80 <= re && found_addrs.size() < 32; pos += kScanChunk) {
                    const size_t want = std::min<size_t>(kScanChunk + 0x80, static_cast<size_t>(re - pos));
                    SIZE_T got = 0;
                    if (!ReadProcessMemory(me, reinterpret_cast<LPCVOID>(pos), chunk.data(), want, &got) || got < 0x80)
                        continue;
                    const size_t lim = std::min<size_t>(got - 0x80, kScanChunk);
                    for (size_t off = 0; off <= lim; off += 16) {
                        uint64_t sig = 0;
                        std::memcpy(&sig, chunk.data() + off, 8);
                        if (sig == kFmSigL2 || sig == kFmSigL3) {
                            const uintptr_t p = pos + off;
                            uint32_t n = 0; float b[3]{}, st[3]{}; uint64_t nrm8 = 0;
                            if (parse_head_hdr(p, chunk.data() + off, n, b, st, nrm8) && is_lucia_nrm(nrm8)) {
                                if (std::find(found_addrs.begin(), found_addrs.end(), p) == found_addrs.end()) {
                                    found_addrs.push_back(p);
                                    if (sig == kFmSigL2) has_lod2 = true;
                                    if (sig == kFmSigL3) has_lod3 = true;
                                }
                            }
                        } else if ((sig == kTeethSigL0 || sig == kTeethSigL1) && found_teeth.size() < 16) {
                            const uintptr_t p = pos + off;
                            uint64_t tsig = 0, tnrm = 0; uint32_t tn = 0; float tb[3]{};
                            if (parse_teeth_hdr(p, chunk.data() + off, tsig, tn, tb, tnrm)) {
                                if (std::find(found_teeth.begin(), found_teeth.end(), p) == found_teeth.end())
                                    found_teeth.push_back(p);
                            }
                        }
                    }
                }
            }
            if (re <= cur) break;
            cur = re;
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        g_heads.erase(std::remove_if(g_heads.begin(), g_heads.end(), [](const HeadMesh& h) {
            return !head_still_valid(h);
        }), g_heads.end());
        g_teeth.erase(std::remove_if(g_teeth.begin(), g_teeth.end(), [](const TeethMesh& t) {
            return !teeth_still_valid(t);
        }), g_teeth.end());

        for (uintptr_t addr : found_addrs) {
            bool exists = false;
            for (const auto& h : g_heads) {
                if (h.at == addr) { exists = true; break; }
            }
            if (exists) continue;
            uint8_t hdr[0x80]{};
            if (!safe_read(addr, hdr, sizeof(hdr))) continue;
            HeadMesh h{};
            h.at = addr;
            uint64_t nrm8 = 0;
            if (!parse_head_hdr(addr, hdr, h.n, h.base, h.step, nrm8)) continue;
            h.orig.resize(h.n);
            if (!safe_read(addr + 0x80, h.orig.data(), size_t(h.n) * 8)) continue;
            // Use the permanent per-LOD first-capture vanilla baseline whenever available so relocated/copied
            // GPU vertex buffers (which already contain our previous edits) NEVER get double-applied!
            const VanillaHeadBaseline* match_vb = nullptr;
            for (const auto& vb : g_vanilla_heads) {
                if (vb.n == h.n &&
                    std::fabs(h.base[0] - vb.base[0]) < 5e-3f &&
                    std::fabs(h.base[1] - vb.base[1]) < 5e-3f &&
                    std::fabs(h.base[2] - vb.base[2]) < 5e-3f &&
                    std::fabs(h.step[0] - vb.step[0]) < 5e-7f &&
                    std::fabs(h.step[1] - vb.step[1]) < 5e-7f &&
                    std::fabs(h.step[2] - vb.step[2]) < 5e-7f) {
                    // Sanity check: verify vertex order & coordinates match within 30mm so we NEVER scramble a mesh!
                    double max_d = 0.0;
                    const uint32_t probes[4] = {0u, h.n / 4u, h.n / 2u, (h.n * 3u) / 4u};
                    for (uint32_t idx : probes) {
                        uint32_t va, vb2, vc;
                        fm_dec(h.orig[idx], va, vb2, vc);
                        const double hx = double(h.base[2]) + double(h.step[2]) * vc;
                        const double hy = double(h.base[1]) + double(h.step[1]) * vb2;
                        const double hz = double(h.base[0]) + double(h.step[0]) * va;
                        const double dx = hx - vb.P[3 * idx + 0];
                        const double dy = hy - vb.P[3 * idx + 1];
                        const double dz = hz - vb.P[3 * idx + 2];
                        const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
                        if (d > max_d) max_d = d;
                    }
                    if (max_d < 0.030) {
                        match_vb = &vb;
                        break;
                    } else {
                        logf("WARNING: baseline mismatch for n=%u (max_d=%.1fmm) -> skipped!",
                             h.n, max_d * 1000.0);
                    }
                }
            }
            if (match_vb) {
                // Use true vanilla 3D positions (meters) and re-encode h.orig with THIS buffer's own h.base/h.step!
                // Prevents both double-application on top of baked static heads AND base/step quantization mismatch.
                h.P = match_vb->P;
                h.orig.resize(h.n);
                for (uint32_t i = 0; i < h.n; ++i)
                    h.orig[i] = fm_encode(h, h.P[3 * i + 0], h.P[3 * i + 1], h.P[3 * i + 2]);
            } else {
                h.P.resize(size_t(h.n) * 3);
                for (uint32_t i = 0; i < h.n; ++i) {
                    uint32_t va, vb, vc;
                    fm_dec(h.orig[i], va, vb, vc);
                    h.P[3 * i + 0] = double(h.base[2]) + double(h.step[2]) * vc;
                    h.P[3 * i + 1] = double(h.base[1]) + double(h.step[1]) * vb;
                    h.P[3 * i + 2] = double(h.base[0]) + double(h.step[0]) * va;
                }
                VanillaHeadBaseline nv{};
                nv.n = h.n;
                std::memcpy(nv.base, h.base, sizeof(h.base));
                std::memcpy(nv.step, h.step, sizeof(h.step));
                nv.orig = h.orig;
                nv.P    = h.P;
                g_vanilla_heads.push_back(std::move(nv));
            }
            if (!compute_landmarks(h)) continue;
            const int lod_id = (h.n == 8983) ? 0 : (h.n == 2958 ? 1 : (h.n == 1680 ? 2 : 3));
            logf("Found Lucia LOD%d head at 0x%016llX (%u verts%s, tipY=%.5f tipZ=%.5f)",
                 lod_id, static_cast<unsigned long long>(h.at), h.n,
                 match_vb ? ", baseline-locked" : ", baseline-captured", h.lm.tipY, h.lm.tipZ);
            bind_custom_morphs_to_head(h);
            if (any_nonzero(g_vals))
                apply_to_head_locked(h, g_vals);
            if (h.at != 0)
                g_heads.push_back(std::move(h));
        }

        for (uintptr_t addr : found_teeth) {
            bool exists = false;
            for (const auto& t : g_teeth) {
                if (t.at == addr) { exists = true; break; }
            }
            if (exists) continue;
            uint8_t hdr[0x80]{};
            if (!safe_read(addr, hdr, sizeof(hdr))) continue;
            TeethMesh t{};
            t.at = addr;
            if (!parse_teeth_hdr(addr, hdr, t.sig, t.n, t.orig_base, t.nrm8)) continue;
            t.cur_y = t.orig_base[1];
            // Always anchor teeth baseY to the exact true vanilla .zdd value so copied/relocated
            // buffers NEVER double-shift!
            t.orig_base[1] = (t.sig == kTeethSigL0) ? -0.10964101f : -0.10921101f;
            logf("Found Lucia teeth mesh (LOD%d) at 0x%016llX (%u verts, curY=%.4f origY=%.4f)",
                 (t.sig == kTeethSigL0) ? 0 : 1, static_cast<unsigned long long>(t.at), t.n, t.cur_y, t.orig_base[1]);
            apply_one_teeth_locked(t, g_vals);
            if (t.at != 0)
                g_teeth.push_back(std::move(t));
        }
    }
    g_last_scan_ms.store(GetTickCount64(), std::memory_order_relaxed);
}

void apply_all_heads()
{
    std::lock_guard<std::mutex> lock(g_state_mutex);
    for (auto& h : g_heads)
        apply_to_head_locked(h, g_vals);
    g_heads.erase(std::remove_if(g_heads.begin(), g_heads.end(), [](const HeadMesh& h) {
        return h.at == 0;
    }), g_heads.end());
    for (auto& t : g_teeth)
        apply_one_teeth_locked(t, g_vals);
    g_teeth.erase(std::remove_if(g_teeth.begin(), g_teeth.end(), [](const TeethMesh& t) {
        return t.at == 0;
    }), g_teeth.end());
}

// ---- Custom Modern Dark UI with Full 2D Grid Gamepad Navigation --------------------------------

constexpr int kWinW = 660;
constexpr int kWinH = 620;

constexpr COLORREF kColBg        = RGB(18, 20, 28);
constexpr COLORREF kColCard      = RGB(26, 29, 41);
constexpr COLORREF kColHeader    = RGB(22, 25, 36);
constexpr COLORREF kColBorder    = RGB(48, 54, 74);
constexpr COLORREF kColBtn       = RGB(35, 39, 55);
constexpr COLORREF kColBtnHover  = RGB(52, 58, 82);
constexpr COLORREF kColAccent    = RGB(232, 86, 134);
constexpr COLORREF kColAccentHov = RGB(248, 108, 154);
constexpr COLORREF kColFocusRing = RGB(255, 255, 255);
constexpr COLORREF kColTrack     = RGB(45, 50, 68);
constexpr COLORREF kColText      = RGB(242, 245, 252);
constexpr COLORREF kColSubText   = RGB(154, 163, 188);

inline const wchar_t* tr(const wchar_t* zh, const wchar_t* en)
{
    return g_lang_en ? en : zh;
}

enum BtnAction {
    ACT_NONE = 0,
    ACT_CLOSE,
    ACT_LANG,
    ACT_HOTKEY,
    ACT_TAB0, ACT_TAB1, ACT_TAB2, ACT_TAB3, ACT_TAB4, ACT_TAB5,
    ACT_SLOT1, ACT_SLOT2, ACT_SLOT3,
    ACT_RESTORE_SLOT,
    ACT_RESET_ALL,
    ACT_SAVE,
    ACT_RESCAN,
    ACT_FACE_DROPDOWN,
};

struct UiButton {
    RECT rc;
    int action;
    std::wstring text;
    bool accent;
    bool active;
};

struct UiSliderRow {
    int slider_id;
    RECT row_rc;
    RECT val_rc;
    RECT track_rc;
    RECT minus_rc;
    RECT plus_rc;
};

// 2D Focus Grid:
// Each grid row is either a slider row (slider_row_idx >= 0) or a list of button actions (excluding ACT_CLOSE).
struct FocusGridRow {
    int slider_row_idx = -1;     // >= 0 means this row is g_rows[slider_row_idx]
    std::vector<int> actions;    // button actions when slider_row_idx < 0
};

// g_hwnd declared earlier above start_background_bake()
HFONT g_f_title = nullptr;
HFONT g_f_sub   = nullptr;
HFONT g_f_btn   = nullptr;
HFONT g_f_label = nullptr;
HFONT g_f_val   = nullptr;

int g_cur_tab = TAB_CHEEK;
int g_focus_r = 3; // start on first slider row
int g_focus_c = 0;

int g_hover_action = ACT_NONE;
int g_hover_slider = -1;
int g_hover_step   = 0;
int g_drag_slider  = -1;
int g_hold_row     = -1;
int g_hold_dir     = 0;
uint64_t g_hold_next_ms = 0;

bool g_dd_open = false;
int  g_dd_hover = 0;
RECT g_dd_btn_rc{256, 130, 624, 166};
constexpr int kDdItemH = 34;

int dd_item_count()
{
    return 1 + static_cast<int>(g_custom_morphs.size());
}

std::wstring dd_item_label(int idx)
{
    if (idx <= 0) return tr(L"原版 (露西亚原脸)", L"Vanilla (Lucia Default)");
    if (idx <= static_cast<int>(g_custom_morphs.size())) return g_custom_morphs[idx - 1].name;
    return L"";
}

RECT dd_popup_rect()
{
    const int vis = std::min(8, dd_item_count());
    return {g_dd_btn_rc.left, g_dd_btn_rc.bottom + 4, g_dd_btn_rc.right, g_dd_btn_rc.bottom + 4 + vis * kDdItemH + 8};
}

void dd_select_item(int idx)
{
    const int max_i = static_cast<int>(g_custom_morphs.size());
    idx = std::clamp(idx, 0, max_i);
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        const float prev = g_vals[SL_CUSTOM_FACE_SEL];
        g_vals[SL_CUSTOM_FACE_SEL] = static_cast<float>(idx);
        if (idx > 0 && prev < 0.5f && g_vals[SL_CUSTOM_MORPH] < 0.01f)
            g_vals[SL_CUSTOM_MORPH] = 1.0f;
    }
    g_dd_open = false;
    g_unsaved_changes = true;
    activate_live_edit_mode(true, true);
    g_rescan_req.store(true, std::memory_order_relaxed);
    g_dirty.store(true, std::memory_order_relaxed);
    sync_custom_face_skin_for_sel(idx);
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

std::wstring g_toast_msg;
uint64_t g_toast_until_ms = 0;
bool g_toast_is_warn = false;

std::vector<UiButton> g_buttons;
std::vector<UiSliderRow> g_rows;
std::vector<FocusGridRow> g_grid;

void set_toast(const wchar_t* msg, bool warn = false)
{
    g_toast_msg = msg;
    g_toast_is_warn = warn;
    g_toast_until_ms = GetTickCount64() + 2800ull;
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

float slider_hi_dyn(int id)
{
    if (id == SL_CUSTOM_FACE_SEL)
        return static_cast<float>(std::max<size_t>(1, g_custom_morphs.size()));
    return kSliders[id].hi;
}

void format_val(int id, float v, wchar_t* buf, size_t cap)
{
    if (id == SL_CUSTOM_FACE_SEL) {
        const int idx = static_cast<int>(std::lround(v));
        if (g_custom_morphs.empty()) wcscpy(buf, g_lang_en ? L"None" : L"无文件");
        else if (idx <= 0) wcscpy(buf, g_lang_en ? L"Vanilla" : L"原版");
        else if (idx <= static_cast<int>(g_custom_morphs.size())) {
            std::wstring nm = g_custom_morphs[idx - 1].name;
            if (nm.size() > 11) nm = nm.substr(0, 10) + L"…";
            wcsncpy(buf, nm.c_str(), cap - 1);
            buf[cap - 1] = L'\0';
        } else {
            swprintf(buf, cap, L"#%d", idx);
        }
    } else if (id == SL_BROW_STYLE) {
        static constexpr const wchar_t* kBrowZh[12] = {
            L"0 原版剑眉", L"1 长平眉",   L"2 柔长平眉", L"3 中细平眉",
            L"4 短密平眉", L"5 短细平眉", L"6 极短平眉", L"7 长款圆眉",
            L"8 短圆眉1",  L"9 短圆眉2",  L"10 精致圆眉", L"11 经典剑眉"
        };
        static constexpr const wchar_t* kBrowEn[12] = {
            L"0 Orig Angle", L"1 Flat Long 1", L"2 Flat Long 2", L"3 Flat Med",
            L"4 Flat Full",  L"5 Flat Fine",   L"6 Flat Mini",   L"7 Round Long",
            L"8 Round S1",   L"9 Round S2",    L"10 Round S3",   L"11 Classic"
        };
        const int idx = std::clamp(static_cast<int>(std::lround(v)), 0, 11);
        wcscpy(buf, g_lang_en ? kBrowEn[idx] : kBrowZh[idx]);
    } else if (id == SL_EYE_HUE) {
        const int hv = std::clamp(static_cast<int>(std::lround(v)), 0, 360);
        if (hv == 0) wcscpy(buf, g_lang_en ? L"Vanilla" : L"原版");
        else if (hv == 1) wcscpy(buf, g_lang_en ? L"Sage Green" : L"浅灰绿");
        else if (hv == 2) wcscpy(buf, g_lang_en ? L"Ice Blue" : L"冰晶蓝");
        else if (hv == 3) wcscpy(buf, g_lang_en ? L"Silver" : L"冷雾灰");
        else {
            const wchar_t* tag = L"";
            if (!g_lang_en) {
                if      (hv < 22 || hv >= 340) tag = L"绯红";
                else if (hv < 52)              tag = L"琥珀";
                else if (hv < 85)              tag = L"金绿";
                else if (hv < 155)             tag = L"翡翠";
                else if (hv < 195)             tag = L"青碧";
                else if (hv < 245)             tag = L"深蓝";
                else if (hv < 295)             tag = L"紫罗兰";
                else                           tag = L"玫红";
                swprintf(buf, cap, L"%d° %ls", hv, tag);
            } else {
                swprintf(buf, cap, L"%d°", hv);
            }
        }
    } else if (kSliders[id].unit == UNIT_MM)
        swprintf(buf, cap, L"%+.1fmm", v * 1000.f);
    else if (kSliders[id].unit == UNIT_DEG) {
        if (v < 0.5f) wcscpy(buf, g_lang_en ? L"Off" : L"原版");
        else swprintf(buf, cap, L"%.0f°", v);
    } else if (kSliders[id].unit == UNIT_IDX) {
        const int idx = static_cast<int>(std::lround(v));
        if (idx <= 0) wcscpy(buf, g_lang_en ? L"Orig" : L"原版");
        else swprintf(buf, cap, L"#%d", idx);
    } else if (id == SL_CUSTOM_MORPH) {
        if (v < 0.005f) wcscpy(buf, g_lang_en ? L"Off" : L"原版");
        else swprintf(buf, cap, L"%.0f%%", v * 100.f);
    } else
        swprintf(buf, cap, L"%+.0f%%", v * 100.f);
}

float step_size_for(int id)
{
    if (kSliders[id].unit == UNIT_MM) return 0.0002f;
    if (kSliders[id].unit == UNIT_DEG) return 5.0f;
    if (kSliders[id].unit == UNIT_IDX) return 1.0f;
    if (id == SL_SKIN_TONE || id == SL_SKIN_WARMTH || id == SL_CUSTOM_MORPH) return 0.02f;
    return 0.01f;
}

void step_slider(int row_idx, int dir)
{
    if (row_idx < 0 || row_idx >= static_cast<int>(g_rows.size()) || dir == 0) return;
    const int id = g_rows[row_idx].slider_id;
    const float st = step_size_for(id);
    const float hi = (id == SL_CUSTOM_FACE_SEL) ? static_cast<float>(g_custom_morphs.size()) : kSliders[id].hi;
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        const float prev = g_vals[id];
        float v = prev + dir * st;
        if (id == SL_EYE_HUE) {
            const int cur = static_cast<int>(std::lround(prev));
            if (dir > 0) {
                if (cur < 3) v = static_cast<float>(cur + 1);
                else if (cur < 5) v = 5.0f;
                else v = static_cast<float>(std::min(360, ((cur / 5) + 1) * 5));
            } else {
                if (cur <= 3) v = static_cast<float>(std::max(0, cur - 1));
                else if (cur <= 5) v = 3.0f;
                else v = static_cast<float>(((cur - 1) / 5) * 5);
            }
        } else if (kSliders[id].unit == UNIT_IDX) v = std::round(v);
        else if (kSliders[id].unit != UNIT_DEG && std::fabs(v) < st * 0.4f) v = 0.f;
        g_vals[id] = std::clamp(v, kSliders[id].lo, hi);
        if (id == SL_CUSTOM_FACE_SEL && prev < 0.5f && g_vals[id] >= 0.5f && g_vals[SL_CUSTOM_MORPH] < 0.01f)
            g_vals[SL_CUSTOM_MORPH] = 1.0f;
    }
    g_unsaved_changes = true;
    if (id < SL_SKIN_TONE) {
        activate_live_edit_mode(true, false);
        g_dirty.store(true, std::memory_order_relaxed);
    } else {
        if (id == SL_EYE_HUE || id == SL_EYE_LIGHT) activate_live_edit_mode(false, true);
        sync_appearance_targets_from_vals();
    }
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

void clamp_focus()
{
    if (g_grid.empty()) { g_focus_r = 0; g_focus_c = 0; return; }
    g_focus_r = std::clamp(g_focus_r, 0, static_cast<int>(g_grid.size()) - 1);
    const auto& gr = g_grid[g_focus_r];
    if (gr.slider_row_idx >= 0) {
        g_focus_c = 0;
    } else {
        g_focus_c = std::clamp(g_focus_c, 0, std::max(0, static_cast<int>(gr.actions.size()) - 1));
    }
}

int focused_button_action()
{
    if (g_focus_r < 0 || g_focus_r >= static_cast<int>(g_grid.size())) return ACT_NONE;
    const auto& gr = g_grid[g_focus_r];
    if (gr.slider_row_idx >= 0 || g_focus_c < 0 || g_focus_c >= static_cast<int>(gr.actions.size()))
        return ACT_NONE;
    return gr.actions[g_focus_c];
}

int focused_slider_row()
{
    if (g_focus_r < 0 || g_focus_r >= static_cast<int>(g_grid.size())) return -1;
    return g_grid[g_focus_r].slider_row_idx;
}

void set_focus_to_action(int act)
{
    for (int r = 0; r < static_cast<int>(g_grid.size()); ++r) {
        for (int c = 0; c < static_cast<int>(g_grid[r].actions.size()); ++c) {
            if (g_grid[r].actions[c] == act) {
                g_focus_r = r;
                g_focus_c = c;
                return;
            }
        }
    }
}

void set_focus_to_slider(int sl_row)
{
    for (int r = 0; r < static_cast<int>(g_grid.size()); ++r) {
        if (g_grid[r].slider_row_idx == sl_row) {
            g_focus_r = r;
            g_focus_c = 0;
            return;
        }
    }
}

void rebuild_layout()
{
    g_buttons.clear();
    g_rows.clear();
    g_grid.clear();

    // Row 0 (Header): CN/EN toggle + Hotkey rebind pill (both focusable) + Close (mouse-only)
    g_buttons.push_back({{kWinW - 234, 11, kWinW - 170, 41}, ACT_LANG,   g_lang_en ? L"中文" : L"EN", false, false});
    g_buttons.push_back({{kWinW - 164, 11, kWinW - 52,  41}, ACT_HOTKEY,
                         g_rebind_listening ? tr(L"请按新键...", L"Press Key...") : format_hotkey_pill(),
                         g_rebind_listening, g_rebind_listening});
    g_buttons.push_back({{kWinW - 46,  11, kWinW - 14,  41}, ACT_CLOSE,  L"×", false, false});
    g_grid.push_back({-1, {ACT_LANG, ACT_HOTKEY}});

    // Row 1: 6 Category Tabs directly below header (y = 64..102)
    const int ty = 64, th = 38, tw = 98, tgap = 6;
    std::vector<int> tab_acts;
    for (int t = 0; t < TAB_COUNT; ++t) {
        int x0 = 20 + t * (tw + tgap);
        int x1 = (t == TAB_COUNT - 1) ? (kWinW - 20) : (x0 + tw);
        g_buttons.push_back({{x0, ty, x1, ty + th}, ACT_TAB0 + t, g_lang_en ? kTabNamesEn[t] : kTabNamesZh[t], false, (t == g_cur_tab)});
        tab_acts.push_back(ACT_TAB0 + t);
    }
    g_grid.push_back({-1, tab_acts});

    // Rows 2..2+N-1: Sliders inside card (y = 118 .. 444, adaptive pitch for 7 / 8 / 9-row tabs)
    int tab_rows = (g_cur_tab == TAB_CHEEK) ? 1 : 0;
    for (int id = 0; id < SL_COUNT; ++id) {
        if (kSliders[id].tab == g_cur_tab && id != SL_CUSTOM_FACE_SEL) ++tab_rows;
    }
    const int row_h    = (tab_rows >= 9) ? 34 : (tab_rows >= 8) ? 37 : 42;
    const int row_step = (tab_rows >= 9) ? 36 : (tab_rows >= 8) ? 39 : 44;
    const int trk_pad  = (tab_rows >= 9) ? 7  : (tab_rows >= 8) ? 8  : 10;
    const int btn_pad  = (tab_rows >= 9) ? 4  : (tab_rows >= 8) ? 5  : 7;
    int y = (tab_rows >= 9) ? 119 : (tab_rows >= 8) ? 122 : 128;
    if (g_cur_tab == TAB_CHEEK) {
        g_dd_btn_rc = {256, y + 3, kWinW - 36, y + 39};
        g_buttons.push_back({g_dd_btn_rc, ACT_FACE_DROPDOWN, L"", false, false});
        g_grid.push_back({-1, {ACT_FACE_DROPDOWN}});
        y += row_step;
    }
    for (int id = 0; id < SL_COUNT; ++id) {
        if (kSliders[id].tab != g_cur_tab) continue;
        if (id == SL_CUSTOM_FACE_SEL) continue;
        UiSliderRow r{};
        r.slider_id = id;
        r.row_rc   = {28,  y,            kWinW - 28, y + row_h};
        r.val_rc   = {256, y,            330,        y + row_h};
        r.track_rc = {342, y + trk_pad,  550,        y + row_h - trk_pad};
        r.minus_rc = {562, y + btn_pad,  590,        y + row_h - btn_pad};
        r.plus_rc  = {596, y + btn_pad,  624,        y + row_h - btn_pad};
        const int idx = static_cast<int>(g_rows.size());
        g_rows.push_back(r);
        g_grid.push_back({idx, {}});
        y += row_step;
    }

    // Row 1 (right below sliders): Save (first/left, prominent) + Slot 1 / 2 / 3 (right) (y = 460..500)
    const int sy = 460, sh = 40;
    g_buttons.push_back({{20, sy, 286, sy + sh}, ACT_SAVE, tr(L"保存当前方案", L"Save Current Slot"), true, false});
    const int sx0 = 296, sgap = 8, slot_w = 109;
    for (int s = 0; s < 3; ++s) {
        int x0 = sx0 + s * (slot_w + sgap);
        int x1 = (s == 2) ? (kWinW - 20) : (x0 + slot_w);
        wchar_t lbl[32]{};
        if (g_lang_en)
            swprintf(lbl, 32, (g_active_slot == s + 1) ? L"● Slot %d" : L"Slot %d", s + 1);
        else
            swprintf(lbl, 32, (g_active_slot == s + 1) ? L"● 方案 %d" : L"方案 %d", s + 1);
        g_buttons.push_back({{x0, sy, x1, sy + sh}, ACT_SLOT1 + s, lbl, false, (g_active_slot == s + 1)});
    }
    g_grid.push_back({-1, {ACT_SAVE, ACT_SLOT1, ACT_SLOT2, ACT_SLOT3}});

    // Row 2 (bottom utility row): Restore Current Slot + Reset All + Rescan Head (y = 510..546)
    const int uy = 510, uh = 36;
    g_buttons.push_back({{20,  uy, 220,        uy + uh}, ACT_RESTORE_SLOT, tr(L"恢复当前方案", L"Restore Slot"), false, false});
    g_buttons.push_back({{230, uy, 430,        uy + uh}, ACT_RESET_ALL,    tr(L"全部原版",     L"Reset All"),    false, false});
    g_buttons.push_back({{440, uy, kWinW - 20, uy + uh}, ACT_RESCAN,       tr(L"重新扫描头部", L"Rescan Head"),  false, false});
    g_grid.push_back({-1, {ACT_RESTORE_SLOT, ACT_RESET_ALL, ACT_RESCAN}});

    clamp_focus();
}

void fill_round_rect(HDC hdc, RECT rc, int radius, COLORREF fill, COLORREF border, int border_w = 1)
{
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = (border_w > 0) ? CreatePen(PS_SOLID, border_w, border) : static_cast<HPEN>(GetStockObject(NULL_PEN));
    HGDIOBJ old_br = SelectObject(hdc, br);
    HGDIOBJ old_pen = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    if (border_w > 0) DeleteObject(pen);
}

void paint_studio(HWND hwnd, HDC hdc_out)
{
    HDC hdc = CreateCompatibleDC(hdc_out);
    HBITMAP bmp = CreateCompatibleBitmap(hdc_out, kWinW, kWinH);
    HGDIOBJ old_bmp = SelectObject(hdc, bmp);
    SetBkMode(hdc, TRANSPARENT);

    RECT full{0, 0, kWinW, kWinH};
    HBRUSH bg_br = CreateSolidBrush(kColBg);
    FillRect(hdc, &full, bg_br);
    DeleteObject(bg_br);

    RECT hdr{0, 0, kWinW, 52};
    HBRUSH hdr_br = CreateSolidBrush(kColHeader);
    FillRect(hdc, &hdr, hdr_br);
    DeleteObject(hdr_br);

    RECT bar{20, 14, 25, 38};
    HBRUSH acc_br = CreateSolidBrush(kColAccent);
    FillRect(hdc, &bar, acc_br);
    DeleteObject(acc_br);

    SelectObject(hdc, g_f_title);
    SetTextColor(hdc, kColText);
    RECT title_rc{34, 10, kWinW - 242, 42};
    DrawTextW(hdc, tr(L"露西亚 3D 全点位捏脸系统  v1.4.0", L"Lucia 3D Face Sculptor  v1.4.0"), -1, &title_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    fill_round_rect(hdc, {20, 114, kWinW - 20, 448}, 12, kColCard, kColBorder, 1);

    const int foc_act = focused_button_action();
    const int foc_sl  = focused_slider_row();

    float snap[SL_COUNT]{};
    size_t head_cnt = 0;
    uint32_t verts = 0;
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        std::memcpy(snap, g_vals, sizeof(snap));
        head_cnt = g_heads.size();
        if (!g_heads.empty()) verts = g_heads[0].n;
    }

    // Draw buttons (with crisp white focus ring when selected by gamepad!)
    for (const auto& b : g_buttons) {
        const bool hov = (b.action == g_hover_action);
        const bool foc = (b.action == foc_act);
        if (b.action == ACT_FACE_DROPDOWN) {
            // Left label for the dropdown row
            SelectObject(hdc, g_f_label);
            SetTextColor(hdc, (hov || foc || g_dd_open) ? RGB(255, 255, 255) : kColText);
            RECT lrc{42, b.rc.top - 3, b.rc.left - 8, b.rc.bottom + 3};
            DrawTextW(hdc, tr(L"自定义脸模 (*.face)", L"Custom Face (*.face)"), -1, &lrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            COLORREF fill = (g_dd_open || hov || foc) ? RGB(42, 48, 68) : kColBtn;
            COLORREF border = (foc || g_dd_open) ? kColFocusRing : (hov ? kColAccent : kColBorder);
            fill_round_rect(hdc, b.rc, 8, fill, border, (foc || g_dd_open) ? 2 : 1);

            const int cur_sel = static_cast<int>(std::lround(snap[SL_CUSTOM_FACE_SEL]));
            std::wstring cur_lbl = dd_item_label(cur_sel);
            if (g_custom_morphs.empty())
                cur_lbl = tr(L"原版 (未找到 *.face 文件)", L"Vanilla (no *.face found)");

            SelectObject(hdc, g_f_btn);
            SetTextColor(hdc, (cur_sel > 0) ? RGB(255, 130, 185) : kColText);
            RECT trc{b.rc.left + 14, b.rc.top, b.rc.right - 34, b.rc.bottom};
            DrawTextW(hdc, cur_lbl.c_str(), -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            RECT arc{b.rc.right - 32, b.rc.top, b.rc.right - 8, b.rc.bottom};
            SetTextColor(hdc, kColSubText);
            DrawTextW(hdc, g_dd_open ? L"▲" : L"▼", -1, &arc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            continue;
        }
        COLORREF fill = kColBtn;
        COLORREF border = kColBorder;
        int bw = 1;
        if (b.accent || b.active) {
            fill = (hov || foc) ? kColAccentHov : kColAccent;
            border = foc ? kColFocusRing : fill;
            bw = foc ? 2 : 1;
        } else if (foc) {
            fill = kColBtnHover;
            border = kColFocusRing;
            bw = 2;
        } else if (hov) {
            fill = kColBtnHover;
            border = RGB(96, 106, 142);
        }
        fill_round_rect(hdc, b.rc, 10, fill, border, bw);
        SelectObject(hdc, g_f_btn);
        SetTextColor(hdc, kColText);
        RECT trc = b.rc;
        if (b.active && g_unsaved_changes && b.action >= ACT_SLOT1 && b.action <= ACT_SLOT3) {
            std::wstring lbl = b.text + L"*";
            DrawTextW(hdc, lbl.c_str(), -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            DrawTextW(hdc, b.text.c_str(), -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }

    // Draw sliders
    for (int i = 0; i < static_cast<int>(g_rows.size()); ++i) {
        const auto& r = g_rows[i];
        const int id = r.slider_id;
        const float v = snap[id];
        const float lo = kSliders[id].lo, hi = slider_hi_dyn(id);
        const float t = std::clamp((v - lo) / (hi - lo), 0.f, 1.f);
        const float t0 = std::clamp((0.f - lo) / (hi - lo), 0.f, 1.f);

        const bool selected = (i == foc_sl);
        const bool hovered  = (i == g_drag_slider || i == g_hover_slider);
        if (selected || hovered) {
            fill_round_rect(hdc, r.row_rc, 8,
                            selected ? RGB(38, 43, 62) : RGB(31, 35, 50),
                            selected ? kColFocusRing : kColBorder, selected ? 2 : 0);
        }
        if (selected) {
            RECT ind{r.row_rc.left + 3, r.row_rc.top + 8, r.row_rc.left + 7, r.row_rc.bottom - 8};
            HBRUSH ibr = CreateSolidBrush(kColAccent);
            FillRect(hdc, &ind, ibr);
            DeleteObject(ibr);
        }

        // Label
        SelectObject(hdc, g_f_label);
        SetTextColor(hdc, (selected || hovered) ? RGB(255, 255, 255) : kColText);
        RECT lrc{r.row_rc.left + 14, r.row_rc.top, r.val_rc.left - 4, r.row_rc.bottom};
        DrawTextW(hdc, g_lang_en ? kSliders[id].label_en : kSliders[id].label_zh, -1, &lrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        // Value (LEFT of track)
        wchar_t vtxt[32]{};
        format_val(id, v, vtxt, 32);
        SelectObject(hdc, g_f_val);
        SetTextColor(hdc, (std::fabs(v) > 1e-6f) ? kColAccentHov : kColSubText);
        RECT vrc = r.val_rc;
        DrawTextW(hdc, vtxt, -1, &vrc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

        // Track
        const int cy = (r.track_rc.top + r.track_rc.bottom) / 2;
        const int tx0 = r.track_rc.left, tx1 = r.track_rc.right, tw = tx1 - tx0;
        fill_round_rect(hdc, {tx0, cy - 4, tx1, cy + 4}, 6, kColTrack, kColTrack, 0);

        const int x0 = tx0 + static_cast<int>(std::round(t0 * tw));
        HBRUSH zbr = CreateSolidBrush(RGB(100, 110, 140));
        RECT zrc{x0 - 1, cy - 7, x0 + 1, cy + 7};
        FillRect(hdc, &zrc, zbr);
        DeleteObject(zbr);

        const int xcur = tx0 + static_cast<int>(std::round(t * tw));
        const int fl = std::min(x0, xcur), fr = std::max(x0, xcur);
        if (fr - fl >= 2)
            fill_round_rect(hdc, {fl, cy - 4, fr, cy + 4}, 6, kColAccent, kColAccent, 0);

        const int rad = (selected || hovered) ? 9 : 7;
        HBRUSH tbr = CreateSolidBrush(RGB(255, 255, 255));
        HPEN tpen = CreatePen(PS_SOLID, 2, kColAccent);
        HGDIOBJ obr = SelectObject(hdc, tbr), open = SelectObject(hdc, tpen);
        Ellipse(hdc, xcur - rad, cy - rad, xcur + rad, cy + rad);
        SelectObject(hdc, obr); SelectObject(hdc, open);
        DeleteObject(tbr); DeleteObject(tpen);

        // [-] and [+] buttons
        const bool hov_m = (i == g_hover_slider && g_hover_step == -1) || (i == g_hold_row && g_hold_dir == -1);
        const bool hov_p = (i == g_hover_slider && g_hover_step == +1) || (i == g_hold_row && g_hold_dir == +1);
        fill_round_rect(hdc, r.minus_rc, 7, hov_m ? kColAccent : kColBtn, hov_m ? kColAccent : kColBorder, 1);
        fill_round_rect(hdc, r.plus_rc,  7, hov_p ? kColAccent : kColBtn, hov_p ? kColAccent : kColBorder, 1);
        SelectObject(hdc, g_f_btn);
        SetTextColor(hdc, kColText);
        RECT mrc = r.minus_rc, prc = r.plus_rc;
        DrawTextW(hdc, L"−", -1, &mrc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        DrawTextW(hdc, L"+", -1, &prc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    // Footer legend + status
    SelectObject(hdc, g_f_sub);
    SetTextColor(hdc, RGB(122, 132, 160));
    RECT pad_rc{22, 556, kWinW - 22, 578};
    wchar_t leg_buf[256]{};
    const std::wstring gp_sym = format_pad_combo(true);
    if (g_lang_en)
        swprintf(leg_buf, 256, L"Pad: %ls Toggle · D-Pad Navigate/Adjust · LB/RB Tabs · A Confirm · X Reset · RS Camera", gp_sym.c_str());
    else
        swprintf(leg_buf, 256, L"手柄: %ls 开关 · ↑↓←→ 全界面导航/调滑条 · LB/RB 切页 · A 确认 · X 归零 · 右摇杆转视角", gp_sym.c_str());
    DrawTextW(hdc, leg_buf, -1, &pad_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    wchar_t sbuf[256]{};
    if (!g_toast_msg.empty() && GetTickCount64() < g_toast_until_ms) {
        swprintf(sbuf, 256, g_toast_is_warn ? L"! %ls" : L"✓ %ls", g_toast_msg.c_str());
        SetTextColor(hdc, g_toast_is_warn ? RGB(245, 196, 92) : RGB(118, 232, 168));
    } else if (g_unsaved_changes) {
        if (g_lang_en)
            swprintf(sbuf, 256, L"! Slot %d has unsaved edits — click Save to keep, or close to revert", g_active_slot);
        else
            swprintf(sbuf, 256, L"! 方案 %d 有未保存修改 — 点【保存】生效，直接关闭将自动还原", g_active_slot);
        SetTextColor(hdc, RGB(245, 196, 92));
    } else if (g_static_baked_mode.load(std::memory_order_relaxed) && !g_live_edit_active.load(std::memory_order_relaxed)) {
        if (g_lang_en)
            swprintf(sbuf, 256, L"● Ready  |  Slot %d", g_active_slot);
        else
            swprintf(sbuf, 256, L"● 已就绪  |  当前: 方案 %d", g_active_slot);
        SetTextColor(hdc, RGB(118, 232, 168));
    } else if (head_cnt > 0) {
        if (g_lang_en)
            swprintf(sbuf, 256, L"● Live Preview (%u verts)  |  Slot %d", verts, g_active_slot);
        else
            swprintf(sbuf, 256, L"● 实时预览中 (%u 顶点)  |  当前: 方案 %d", verts, g_active_slot);
        SetTextColor(hdc, kColSubText);
    } else {
        swprintf(sbuf, 256, L"○ %ls", tr(L"等待露西亚加载 (进游戏后自动锁定)", L"Waiting for Lucia head mesh..."));
        SetTextColor(hdc, RGB(230, 185, 100));
    }
    RECT src{22, 582, kWinW - 22, 608};
    DrawTextW(hdc, sbuf, -1, &src, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Draw floating dropdown popup ON TOP of all sliders/buttons when open
    if (g_dd_open && g_cur_tab == TAB_CHEEK) {
        RECT prc = dd_popup_rect();
        fill_round_rect(hdc, prc, 10, RGB(24, 28, 42), kColAccent, 2);
        const int cur_sel = static_cast<int>(std::lround(snap[SL_CUSTOM_FACE_SEL]));
        const int cnt = std::min(8, dd_item_count());
        for (int k = 0; k < cnt; ++k) {
            RECT irc{prc.left + 6, prc.top + 4 + k * kDdItemH, prc.right - 6, prc.top + 4 + (k + 1) * kDdItemH - 2};
            const bool is_cur = (k == cur_sel);
            const bool is_hov = (k == g_dd_hover);
            if (is_hov) {
                fill_round_rect(hdc, irc, 6, kColAccent, kColFocusRing, 1);
            } else if (is_cur) {
                fill_round_rect(hdc, irc, 6, RGB(44, 34, 54), kColAccent, 1);
            }
            SelectObject(hdc, g_f_btn);
            SetTextColor(hdc, is_hov ? RGB(255, 255, 255) : (is_cur ? RGB(255, 148, 198) : kColText));
            std::wstring txt = (is_cur ? L"✓  " : L"    ") + dd_item_label(k);
            RECT trc{irc.left + 10, irc.top, irc.right - 10, irc.bottom};
            DrawTextW(hdc, txt.c_str(), -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }

    HPEN bpen = CreatePen(PS_SOLID, 1, kColBorder);
    HGDIOBJ op = SelectObject(hdc, bpen), ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, 0, 0, kWinW, kWinH);
    SelectObject(hdc, op); SelectObject(hdc, ob);
    DeleteObject(bpen);

    BitBlt(hdc_out, 0, 0, kWinW, kWinH, hdc, 0, 0, SRCCOPY);
    SelectObject(hdc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(hdc);
}

int g_pending_confirm_act = ACT_NONE;
uint64_t g_pending_confirm_until = 0;

void revert_unsaved_changes()
{
    if (!g_unsaved_changes) return;
    g_unsaved_changes = false;
    if (g_committed_slot >= 1 && g_committed_slot <= 3 && load_slot_from_ini(g_committed_slot)) {
        logf("Panel closed without saving -> reverted to saved slot %d", g_committed_slot);
    } else {
        {
            std::lock_guard<std::mutex> lock(g_state_mutex);
            std::memset(g_vals, 0, sizeof(g_vals));
        }
        g_dirty.store(true, std::memory_order_relaxed);
        sync_appearance_targets_from_vals(true);
        sync_custom_face_skin_for_sel(0);
        logf("Panel closed without saving (no saved slot) -> reverted to vanilla");
    }
}

void set_panel_visible(bool show)
{
    if (!g_hwnd) return;
    if (show) {
        rebuild_layout();
        g_panel_open.store(true, std::memory_order_relaxed);
        if (g_cur_tab == TAB_SKIN)
            mirror_unlock::prepare_lucia_brow_cache();
        ShowWindow(g_hwnd, SW_SHOW);
        SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        InvalidateRect(g_hwnd, nullptr, FALSE);
    } else {
        g_dd_open = false;
        g_rebind_listening = false;
        g_rebind_wait_release = false;
        g_pending_confirm_act = ACT_NONE;
        g_pending_confirm_until = 0;
        revert_unsaved_changes();
        mirror_unlock::release_lucia_brow_cache();
        g_panel_open.store(false, std::memory_order_relaxed);
        // Suppress game pad briefly for 220ms after closing so the RB+Down release never leaks to game
        g_suppress_game_until_ms.store(GetTickCount64() + 220ull, std::memory_order_relaxed);
        ShowWindow(g_hwnd, SW_HIDE);
    }
}

void update_slider_from_x(int row_idx, int mx)
{
    if (row_idx < 0 || row_idx >= static_cast<int>(g_rows.size())) return;
    set_focus_to_slider(row_idx);
    const auto& r = g_rows[row_idx];
    const int id = r.slider_id;
    const float t = std::clamp(static_cast<float>(mx - r.track_rc.left) / std::max<int>(1, r.track_rc.right - r.track_rc.left), 0.f, 1.f);
    const float hi = (id == SL_CUSTOM_FACE_SEL) ? static_cast<float>(g_custom_morphs.size()) : kSliders[id].hi;
    float v = kSliders[id].lo + t * (hi - kSliders[id].lo);
    if (id == SL_EYE_HUE) {
        if (v < 3.5f) v = std::round(v);
        else v = std::max(5.0f, std::round(v / 5.0f) * 5.0f);
    } else if (kSliders[id].unit == UNIT_IDX) {
        v = std::round(v);
    } else if (kSliders[id].unit != UNIT_DEG) {
        const float span = hi - kSliders[id].lo;
        if (std::fabs(v) < span * 0.015f) v = 0.f;
    }
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        const float prev = g_vals[id];
        g_vals[id] = std::clamp(v, kSliders[id].lo, hi);
        if (id == SL_CUSTOM_FACE_SEL && prev < 0.5f && g_vals[id] >= 0.5f && g_vals[SL_CUSTOM_MORPH] < 0.01f)
            g_vals[SL_CUSTOM_MORPH] = 1.0f;
    }
    g_unsaved_changes = true;
    if (id < SL_SKIN_TONE) {
        activate_live_edit_mode(true, false);
        g_dirty.store(true, std::memory_order_relaxed);
    } else {
        if (id == SL_EYE_HUE || id == SL_EYE_LIGHT) activate_live_edit_mode(false, true);
        sync_appearance_targets_from_vals();
    }
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

void reset_all_to_vanilla()
{
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        std::memset(g_vals, 0, sizeof(g_vals));
    }
    g_unsaved_changes = true;
    activate_live_edit_mode(true, true);
    g_dirty.store(true, std::memory_order_relaxed);
    sync_appearance_targets_from_vals(true);
    sync_custom_face_skin_for_sel(0);
    logf("Reset all sliders to vanilla preview (slot %d)", g_active_slot);
    set_toast(tr(L"已恢复原版预览（点【保存】才会永久生效）", L"Reset to vanilla preview (click Save to keep)"));
}

void switch_slot(int slot)
{
    // If clicking the ALREADY active slot, never wipe unsaved edits!
    // Use "恢复当前方案" explicitly to reload saved values of the current slot.
    if (slot == g_active_slot) {
        wchar_t m[96]{};
        if (g_unsaved_changes)
            swprintf(m, 96, tr(L"当前已在 方案 %d（有未保存修改，点保存生效或点恢复撤销）", L"On Slot %d (unsaved edits: Save or Restore)"), slot);
        else
            swprintf(m, 96, tr(L"当前已在 方案 %d", L"Already on Slot %d"), slot);
        set_toast(m);
        return;
    }
    if (load_slot_from_ini(slot)) {
        g_committed_slot = slot;
        g_unsaved_changes = false;
        activate_live_edit_mode(true, true);
        g_rescan_req.store(true, std::memory_order_relaxed);
        wchar_t sbuf[16]{};
        swprintf(sbuf, 16, L"%d", slot);
        WritePrivateProfileStringW(L"General", L"ActiveSlot", sbuf, g_ini_path);
        rebuild_layout();
        wchar_t m[64]{};
        swprintf(m, 64, tr(L"已切换至 方案 %d（点保存生效）", L"Loaded Slot %d (click Save to apply)"), slot);
        set_toast(m);
    } else {
        g_active_slot = slot;
        g_unsaved_changes = true;
        rebuild_layout();
        wchar_t m[96]{};
        swprintf(m, 96, tr(L"已切换至空方案 %d（未保存，点保存写入或退出还原）", L"Switched to empty Slot %d (click Save or close to revert)"), slot);
        set_toast(m, true);
    }
}

void handle_button(int act)
{
    const uint64_t now = GetTickCount64();
    if (act != g_pending_confirm_act) {
        g_pending_confirm_act = ACT_NONE;
        g_pending_confirm_until = 0;
    }

    if (act == ACT_CLOSE) {
        set_panel_visible(false);
    } else if (act == ACT_LANG) {
        g_lang_en = !g_lang_en;
        WritePrivateProfileStringW(L"General", L"Lang", g_lang_en ? L"en" : L"zh", g_ini_path);
        rebuild_layout();
        InvalidateRect(g_hwnd, nullptr, FALSE);
    } else if (act == ACT_HOTKEY) {
        g_dd_open = false;
        g_rebind_listening = !g_rebind_listening;
        g_rebind_wait_release = g_rebind_listening;
        rebuild_layout();
        if (g_rebind_listening)
            set_toast(tr(L"按键盘任意键改快捷键，或同时按两个手柄键改组合（ESC 取消）",
                         L"Press any keyboard key OR 2 gamepad buttons to rebind (ESC cancels)"), true);
        else
            set_toast(tr(L"已取消改键", L"Rebind cancelled"));
        InvalidateRect(g_hwnd, nullptr, FALSE);
    } else if (act >= ACT_TAB0 && act <= ACT_TAB5) {
        g_dd_open = false;
        g_cur_tab = act - ACT_TAB0;
        if (g_cur_tab == TAB_SKIN)
            mirror_unlock::prepare_lucia_brow_cache();
        rebuild_layout();
        InvalidateRect(g_hwnd, nullptr, FALSE);
    } else if (act == ACT_FACE_DROPDOWN) {
        if (g_dd_open) {
            g_dd_open = false;
        } else {
            g_dd_open = true;
            std::lock_guard<std::mutex> lock(g_state_mutex);
            g_dd_hover = std::clamp(static_cast<int>(std::lround(g_vals[SL_CUSTOM_FACE_SEL])), 0, dd_item_count() - 1);
        }
        InvalidateRect(g_hwnd, nullptr, FALSE);
    } else if (act == ACT_RESTORE_SLOT) {
        if (load_slot_from_ini(g_active_slot)) {
            g_committed_slot = g_active_slot;
            g_unsaved_changes = false;
            activate_live_edit_mode(true, true);
            wchar_t m[64]{};
            swprintf(m, 64, tr(L"已恢复 方案 %d 已保存的数值", L"Restored saved values of Slot %d"), g_active_slot);
            set_toast(m);
        } else {
            wchar_t m[64]{};
            swprintf(m, 64, tr(L"方案 %d 尚未保存过", L"Slot %d has no saved data yet"), g_active_slot);
            set_toast(m, true);
        }
    } else if (act == ACT_RESET_ALL) {
        if (g_pending_confirm_act == act && now < g_pending_confirm_until) {
            g_pending_confirm_act = ACT_NONE;
            g_pending_confirm_until = 0;
            reset_all_to_vanilla();
        } else {
            g_pending_confirm_act = act;
            g_pending_confirm_until = now + 3000ull;
            set_toast(tr(L"再按一次确认全部恢复原版！", L"Press again to confirm Reset All!"), true);
        }
    } else if (act >= ACT_SLOT1 && act <= ACT_SLOT3) {
        switch_slot(act - ACT_SLOT1 + 1);
    } else if (act == ACT_SAVE) {
        save_slot_to_ini(g_active_slot);
        mirror_unlock::commit_lucia_brow_style();
        g_committed_slot = g_active_slot;
        g_unsaved_changes = false;
        rebuild_layout();
        set_toast(g_lang_en ? L"Saved!" : L"保存成功！", false);
        InvalidateRect(g_hwnd, nullptr, FALSE);
    } else if (act == ACT_RESCAN) {
        load_all_custom_face_morphs();
        activate_live_edit_mode(true, true);
        {
            std::lock_guard<std::mutex> lock(g_state_mutex);
            for (auto& h : g_heads) bind_custom_morphs_to_head(h);
        }
        g_rescan_req.store(true, std::memory_order_relaxed);
        set_toast(tr(L"正在重新扫描头部与 *.face 脸模...", L"Rescanning head & *.face files..."));
    }
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        paint_studio(hwnd, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN: {
        const POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (g_dd_open && g_cur_tab == TAB_CHEEK) {
            RECT prc = dd_popup_rect();
            if (PtInRect(&prc, pt)) {
                const int idx = (pt.y - (prc.top + 4)) / kDdItemH;
                if (idx >= 0 && idx < std::min(8, dd_item_count()))
                    dd_select_item(idx);
                return 0;
            }
            g_dd_open = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            if (PtInRect(&g_dd_btn_rc, pt)) return 0; // clicked header button to close
        }
        for (const auto& b : g_buttons) {
            if (PtInRect(&b.rc, pt)) {
                if (b.action != ACT_CLOSE) set_focus_to_action(b.action);
                handle_button(b.action);
                return 0;
            }
        }
        for (int i = 0; i < static_cast<int>(g_rows.size()); ++i) {
            if (PtInRect(&g_rows[i].minus_rc, pt)) {
                set_focus_to_slider(i);
                g_hold_row = i; g_hold_dir = -1;
                g_hold_next_ms = GetTickCount64() + 280ull;
                SetCapture(hwnd);
                step_slider(i, -1);
                return 0;
            }
            if (PtInRect(&g_rows[i].plus_rc, pt)) {
                set_focus_to_slider(i);
                g_hold_row = i; g_hold_dir = +1;
                g_hold_next_ms = GetTickCount64() + 280ull;
                SetCapture(hwnd);
                step_slider(i, +1);
                return 0;
            }
            RECT hit = g_rows[i].track_rc;
            hit.left -= 8; hit.right += 8;
            if (PtInRect(&hit, pt)) {
                g_drag_slider = i;
                SetCapture(hwnd);
                update_slider_from_x(i, pt.x);
                return 0;
            }
            if (PtInRect(&g_rows[i].row_rc, pt)) {
                set_focus_to_slider(i);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (pt.y <= 52) {
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        const POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (g_dd_open && g_cur_tab == TAB_CHEEK) {
            RECT prc = dd_popup_rect();
            int new_h = -1;
            if (PtInRect(&prc, pt)) {
                const int idx = (pt.y - (prc.top + 4)) / kDdItemH;
                if (idx >= 0 && idx < std::min(8, dd_item_count())) new_h = idx;
            }
            if (new_h != g_dd_hover) {
                g_dd_hover = new_h;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (g_drag_slider >= 0) {
            update_slider_from_x(g_drag_slider, pt.x);
            return 0;
        }
        int new_act = ACT_NONE, new_sl = -1, new_st = 0;
        for (const auto& b : g_buttons) {
            if (PtInRect(&b.rc, pt)) { new_act = b.action; break; }
        }
        for (int i = 0; i < static_cast<int>(g_rows.size()); ++i) {
            if (PtInRect(&g_rows[i].row_rc, pt)) {
                new_sl = i;
                if (PtInRect(&g_rows[i].minus_rc, pt)) new_st = -1;
                else if (PtInRect(&g_rows[i].plus_rc, pt)) new_st = +1;
                break;
            }
        }
        if (new_act != g_hover_action || new_sl != g_hover_slider || new_st != g_hover_step) {
            g_hover_action = new_act;
            g_hover_slider = new_sl;
            g_hover_step   = new_st;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (g_drag_slider >= 0 || g_hold_row >= 0) {
            g_drag_slider = -1;
            g_hold_row = -1;
            g_hold_dir = 0;
            ReleaseCapture();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_TIMER:
        if (IsWindowVisible(hwnd))
            InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_CLOSE:
        set_panel_visible(false);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void create_overlay_window(HINSTANCE hinst)
{
    g_f_title = CreateFontW(22, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    g_f_sub   = CreateFontW(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    g_f_btn   = CreateFontW(17, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    g_f_label = CreateFontW(17, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    g_f_val   = CreateFontW(16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_SWISS, L"Consolas");

    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = 0;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"LuciaFaceSculptStudioV6";
    RegisterClassExW(&wc);

    g_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW,
        wc.lpszClassName, L"Lucia 3D Face Sculptor v6",
        WS_POPUP,
        32, 48, kWinW, kWinH, nullptr, nullptr, hinst, nullptr);

    SetLayeredWindowAttributes(g_hwnd, 0, 242, LWA_ALPHA);
    rebuild_layout();
    set_focus_to_slider(0);
    SetTimer(g_hwnd, 1, 1000, nullptr);
}

void move_focus_ud(int dir)
{
    if (g_grid.empty()) return;
    g_focus_r = (g_focus_r + dir + static_cast<int>(g_grid.size())) % static_cast<int>(g_grid.size());
    clamp_focus();
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

void move_focus_or_adjust_lr(int dir)
{
    const int sl = focused_slider_row();
    if (sl >= 0) {
        step_slider(sl, dir);
    } else if (g_focus_r >= 0 && g_focus_r < static_cast<int>(g_grid.size())) {
        const auto& acts = g_grid[g_focus_r].actions;
        if (!acts.empty()) {
            g_focus_c = (g_focus_c + dir + static_cast<int>(acts.size())) % static_cast<int>(acts.size());
            InvalidateRect(g_hwnd, nullptr, FALSE);
        }
    }
}

DWORD WINAPI ui_thread(LPVOID param)
{
    HINSTANCE hinst = reinterpret_cast<HINSTANCE>(param);
    create_overlay_window(hinst);

    bool prev_vk_down = false;
    WORD prev_w = 0;
    bool rb_used_combo = false;
    bool lb_used_combo = false;
    uint64_t pad_lr_next_ms = 0;
    uint64_t pad_ud_next_ms = 0;
    int prev_lr = 0, prev_ud = 0;

    static constexpr int kBindableVks[] = {
        VK_F1, VK_F2, VK_F3, VK_F4, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_F10, VK_F11, VK_F12,
        VK_INSERT, VK_DELETE, VK_HOME, VK_END, VK_PRIOR, VK_NEXT, VK_PAUSE, VK_SCROLL,
        VK_NUMPAD0, VK_NUMPAD1, VK_NUMPAD2, VK_NUMPAD3, VK_NUMPAD4,
        VK_NUMPAD5, VK_NUMPAD6, VK_NUMPAD7, VK_NUMPAD8, VK_NUMPAD9,
        '0','1','2','3','4','5','6','7','8','9',
        'A','B','C','D','E','F','G','H','I','J','K','L','M',
        'N','O','P','Q','R','S','T','U','V','W','X','Y','Z'
    };

    MSG msg{};
    for (;;) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        const uint64_t now = GetTickCount64();

        if (g_hold_row >= 0 && g_hold_dir != 0 && now >= g_hold_next_ms) {
            g_hold_next_ms = now + 45ull;
            step_slider(g_hold_row, g_hold_dir);
        }

        // Live hotkey rebind mode (when user clicked the top-right hotkey pill)
        if (g_rebind_listening && g_panel_open.load(std::memory_order_relaxed)) {
            XINPUT_STATE rst{};
            const WORD rw = (read_raw_xinput(&rst) == ERROR_SUCCESS) ? rst.Gamepad.wButtons : 0;
            if (g_rebind_wait_release) {
                const bool lmb = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
                const bool esc = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
                if (!lmb && !esc && rw == 0) g_rebind_wait_release = false;
                prev_w = rw;
                Sleep(16);
                continue;
            }
            if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0) {
                g_rebind_listening = false;
                rebuild_layout();
                set_toast(tr(L"已取消改键", L"Rebind cancelled"));
                InvalidateRect(g_hwnd, nullptr, FALSE);
                prev_w = rw;
                Sleep(16);
                continue;
            }
            int picked_vk = 0;
            for (int vk : kBindableVks) {
                if ((GetAsyncKeyState(vk) & 0x8000) != 0) { picked_vk = vk; break; }
            }
            if (picked_vk != 0) {
                g_toggle_vk = picked_vk;
                g_rebind_listening = false;
                save_hotkeys_to_ini();
                rebuild_layout();
                wchar_t msg_b[96]{};
                swprintf(msg_b, 96, tr(L"键盘开关快捷键已改为: %ls", L"Keyboard hotkey set to: %ls"),
                         vk_to_name(picked_vk).c_str());
                set_toast(msg_b);
                InvalidateRect(g_hwnd, nullptr, FALSE);
                prev_vk_down = true;
                prev_w = rw;
                Sleep(16);
                continue;
            }
            // Check 2-button gamepad combo
            WORD pad_btns[2]{}; int pad_cnt = 0;
            for (const auto& b : kNamedPadBtns) {
                if (b.mask == XINPUT_GAMEPAD_BACK && pad_cnt > 0 && pad_btns[0] == XINPUT_GAMEPAD_BACK) continue;
                if (rw & b.mask) {
                    bool dup = (pad_cnt > 0 && pad_btns[0] == b.mask);
                    if (!dup && pad_cnt < 2) pad_btns[pad_cnt++] = b.mask;
                }
            }
            if (pad_cnt == 2) {
                g_toggle_pad_a = pad_btns[0];
                g_toggle_pad_b = pad_btns[1];
                g_rebind_listening = false;
                save_hotkeys_to_ini();
                rebuild_layout();
                wchar_t msg_b[96]{};
                swprintf(msg_b, 96, tr(L"手柄开关组合键已改为: %ls", L"Gamepad combo set to: %ls"),
                         format_pad_combo(true).c_str());
                set_toast(msg_b);
                InvalidateRect(g_hwnd, nullptr, FALSE);
                if ((rw & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0) rb_used_combo = true;
                if ((rw & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0)  lb_used_combo = true;
                prev_w = rw;
                Sleep(16);
                continue;
            }
            prev_w = rw;
            Sleep(16);
            continue;
        }

        const bool vk_now = (g_toggle_vk != 0) && ((GetAsyncKeyState(g_toggle_vk) & 0x8000) != 0);
        if (vk_now && !prev_vk_down) set_panel_visible(!g_panel_open.load(std::memory_order_relaxed));
        prev_vk_down = vk_now;

        XINPUT_STATE st{};
        if (read_raw_xinput(&st) == ERROR_SUCCESS) {
            const bool rs_moved = (std::abs(st.Gamepad.sThumbRX) > 4000) || (std::abs(st.Gamepad.sThumbRY) > 4000);
            g_rs_active.store(rs_moved, std::memory_order_relaxed);
            const WORD w = st.Gamepad.wButtons;
            const WORD rising  = static_cast<WORD>(w & ~prev_w);
            const WORD falling = static_cast<WORD>(prev_w & ~w);

            const bool rb_down = (w & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
            const bool lb_down = (w & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
            const bool pad_a_now = (g_toggle_pad_a != 0) && ((w & g_toggle_pad_a) != 0);
            const bool pad_b_now = (g_toggle_pad_b != 0) && ((w & g_toggle_pad_b) != 0);

            // Customizable 2-button gamepad combo (default RB + D-Pad Down)
            if (g_toggle_pad_a && g_toggle_pad_b &&
                ((pad_a_now && (rising & g_toggle_pad_b)) || (pad_b_now && (rising & g_toggle_pad_a)))) {
                if (rb_down) rb_used_combo = true;
                if (lb_down) lb_used_combo = true;
                set_panel_visible(!g_panel_open.load(std::memory_order_relaxed));
            } else if (g_panel_open.load(std::memory_order_relaxed)) {
                if (g_dd_open && g_cur_tab == TAB_CHEEK) {
                    // Gamepad navigation inside open dropdown popup
                    int ud = 0;
                    if (!rb_down) {
                        if ((w & XINPUT_GAMEPAD_DPAD_UP) || st.Gamepad.sThumbLY > 18000) ud = -1;
                        else if ((w & XINPUT_GAMEPAD_DPAD_DOWN) || st.Gamepad.sThumbLY < -18000) ud = +1;
                    }
                    if (ud != 0) {
                        if (ud != prev_ud || now >= pad_ud_next_ms) {
                            pad_ud_next_ms = now + (ud != prev_ud ? 240ull : 100ull);
                            const int cnt = std::min(8, dd_item_count());
                            if (cnt > 0) {
                                g_dd_hover = (std::max(0, g_dd_hover) + ud + cnt) % cnt;
                                InvalidateRect(g_hwnd, nullptr, FALSE);
                            }
                        }
                    }
                    prev_ud = ud;
                    if (rising & XINPUT_GAMEPAD_A) {
                        if (g_dd_hover >= 0) dd_select_item(g_dd_hover);
                        else { g_dd_open = false; InvalidateRect(g_hwnd, nullptr, FALSE); }
                    }
                    if (rising & XINPUT_GAMEPAD_B) {
                        g_dd_open = false;
                        InvalidateRect(g_hwnd, nullptr, FALSE);
                    }
                    if (!rb_down) rb_used_combo = false;
                    if (!lb_down) lb_used_combo = false;
                    prev_w = w;
                    continue;
                }
                // LB / RB quick tab switch
                if ((falling & XINPUT_GAMEPAD_LEFT_SHOULDER) && !lb_used_combo) {
                    g_dd_open = false;
                    g_cur_tab = (g_cur_tab + TAB_COUNT - 1) % TAB_COUNT;
                    if (g_cur_tab == TAB_SKIN)
                        mirror_unlock::prepare_lucia_brow_cache();
                    rebuild_layout();
                    set_focus_to_slider(0);
                    InvalidateRect(g_hwnd, nullptr, FALSE);
                }
                if ((falling & XINPUT_GAMEPAD_RIGHT_SHOULDER) && !rb_used_combo) {
                    g_dd_open = false;
                    g_cur_tab = (g_cur_tab + 1) % TAB_COUNT;
                    if (g_cur_tab == TAB_SKIN)
                        mirror_unlock::prepare_lucia_brow_cache();
                    rebuild_layout();
                    set_focus_to_slider(0);
                    InvalidateRect(g_hwnd, nullptr, FALSE);
                }

                // Up/Down navigation across ENTIRE UI (D-Pad or Left Stick)
                int ud = 0;
                if (!rb_down) {
                    if ((w & XINPUT_GAMEPAD_DPAD_UP) || st.Gamepad.sThumbLY > 18000) ud = -1;
                    else if ((w & XINPUT_GAMEPAD_DPAD_DOWN) || st.Gamepad.sThumbLY < -18000) ud = +1;
                }
                if (ud != 0) {
                    if (ud != prev_ud) {
                        pad_ud_next_ms = now + 260ull;
                        move_focus_ud(ud);
                    } else if (now >= pad_ud_next_ms) {
                        pad_ud_next_ms = now + 100ull;
                        move_focus_ud(ud);
                    }
                }
                prev_ud = ud;

                // Left/Right: move between buttons on button rows, or adjust value on slider rows
                int lr = 0;
                if ((w & XINPUT_GAMEPAD_DPAD_LEFT) || st.Gamepad.sThumbLX < -18000) lr = -1;
                else if ((w & XINPUT_GAMEPAD_DPAD_RIGHT) || st.Gamepad.sThumbLX > 18000) lr = +1;
                if (lr != 0) {
                    const bool on_slider = (focused_slider_row() >= 0);
                    if (lr != prev_lr) {
                        pad_lr_next_ms = now + (on_slider ? 220ull : 260ull);
                        move_focus_or_adjust_lr(lr);
                    } else if (now >= pad_lr_next_ms) {
                        pad_lr_next_ms = now + (on_slider ? 40ull : 130ull);
                        move_focus_or_adjust_lr(lr);
                    }
                }
                prev_lr = lr;

                // A: confirm focused button
                if (rising & XINPUT_GAMEPAD_A) {
                    const int act = focused_button_action();
                    if (act != ACT_NONE) handle_button(act);
                }

                // X: reset focused slider to 0
                if (rising & XINPUT_GAMEPAD_X) {
                    const int sl = focused_slider_row();
                    if (sl >= 0 && sl < static_cast<int>(g_rows.size())) {
                        const int sid = g_rows[sl].slider_id;
                        {
                            std::lock_guard<std::mutex> lock(g_state_mutex);
                            g_vals[sid] = 0.f;
                        }
                        g_unsaved_changes = true;
                        if (sid < SL_SKIN_TONE) {
                            activate_live_edit_mode(true, false);
                            g_dirty.store(true, std::memory_order_relaxed);
                        } else {
                            if (sid == SL_EYE_HUE || sid == SL_EYE_LIGHT) activate_live_edit_mode(false, true);
                            sync_appearance_targets_from_vals();
                        }
                        set_toast(tr(L"已归零当前滑条 (X)", L"Slider reset to 0 (X)"));
                    }
                }
            }

            if (!rb_down) rb_used_combo = false;
            if (!lb_down) lb_used_combo = false;
            prev_w = w;
        }
        Sleep(15);
    }
    return 0;
}

DWORD WINAPI worker_thread(LPVOID param)
{
    HMODULE self = reinterpret_cast<HMODULE>(param);
    init_paths(self);
    logf("LuciaFaceSculpt v1.4.0 started (0ms All-LOD D3D12 Texture Channel + Event-Driven 3D Head Studio)");

    load_initial_ini();
    install_xinput_hooks();
    d3d12_tex_swap::init(logf, []() {
        g_skin_force_refresh.store(true, std::memory_order_relaxed);
        g_skin_dirty.store(true, std::memory_order_relaxed);
    });

    for (int i = 0; i < 600 && !g_game_base; ++i) {
        g_game_base = find_game_image();
        if (!g_game_base) Sleep(50);
    }
    if (!g_game_base) {
        logf("ERROR: GTA VI 1.0.2.1 executable image not found");
        return 0;
    }
    logf("Found game_scarlett_master.exe at 0x%016llX", static_cast<unsigned long long>(g_game_base));
    Sleep(400);
    install_pad_native_hooks(g_game_base);
    mirror_unlock::init(
        g_game_base,
        [](const char* msg) { logf("%s", msg); },
        []() -> bool { return g_panel_open.load(std::memory_order_relaxed); });
    mirror_unlock::set_on_brow_swapped_cb([]() {
        g_brow_force_refresh.store(true, std::memory_order_relaxed);
        g_brow_dirty.store(true, std::memory_order_relaxed);
    });

    HANDLE ui = CreateThread(nullptr, 0, ui_thread, self, 0, nullptr);
    if (ui) CloseHandle(ui);

    Sleep(2000);
    uint64_t last_apply_ms = 0;
    uint64_t delayed_scan_at_ms = 0;
    for (;;) {
        const uint64_t now = GetTickCount64();

        // Purely event-driven head scan (ZERO periodic polling!):
        // Runs once when Lucia spawns (or reloads), or when the user edits sliders / switches .face / Slot.
        bool need_scan = g_rescan_req.exchange(false, std::memory_order_relaxed);
        if (g_ped_reloaded.exchange(false, std::memory_order_relaxed)) {
            std::lock_guard<std::mutex> lock(g_state_mutex);
            if (any_nonzero(g_vals)) {
                need_scan = true;
                delayed_scan_at_ms = now + 1500ull;
            }
        }
        if (!need_scan && delayed_scan_at_ms != 0 && now >= delayed_scan_at_ms) {
            delayed_scan_at_ms = 0;
            need_scan = true;
        }
        if (need_scan) scan_lucia_heads();

        if (g_dirty.load(std::memory_order_relaxed) && (now - last_apply_ms) >= 30ull) {
            g_dirty.store(false, std::memory_order_relaxed);
            last_apply_ms = now;
            apply_all_heads();
        }
        Sleep(25);
    }
    return 0;
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        HANDLE th = CreateThread(nullptr, 0, worker_thread, hinst, 0, nullptr);
        if (th) CloseHandle(th);
    }
    return TRUE;
}
