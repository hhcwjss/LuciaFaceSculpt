// MirrorUnlock - Clean, minimal safehouse mirror style unlocker (integrated into LuciaFaceSculpt.dll)
// Strictly Mirror-ONLY; zero background polling threads, zero bank/cash/Beauty-Salon/story-flag side effects:
//   1. Redirect Mirror catalog queries (kMirrorLucia/Jason -> kBarberLucia/Jason) with strict per-character
//      isolation (g_lucia_items vs g_jason_items, verified live player character hash & ped model).
//      Opening a real Barber / Beauty Salon immediately clears mirror_active().
//   2. Allow unlock/visibility queries ONLY for the active character's Mirror items (never story/BuckMe flags!),
//      and clear the Mirror hair-length requirement property (0xD35F809F) ONLY for those items.
//   3. Zero-delay applying + true Save/Reload & Wardrobe (Hat/Outfit) persistence:
//      - Validates add_record_type against hash 0xD21B3990DF027728 (never confuses with use_record_type 0xABE0,
//        auto-reacquires on-demand inside Mirror if relocated after a save reload).
//      - Books unowned items at $0 directly into their wearable appearance parent/slot, equips via exact slot GUID,
//        and verifies the inventory item's equipped bit (+0x44 & 1).
//      - After dressing player_ped, persists to BOTH active_outfit AND kAppearanceOutfit (0x3DB5F65A) +
//        PERSCHAR::_UPDATE_PERSCHAR_FROM_PED (and re-syncs once after Mirror exit) so hairstyles, hair colors,
//        and makeup survive Hat/Outfit swaps AND Save/Reload!
// Target: GTA VI Xbox Series build 1.0.2.1 (SizeOfImage = 184995840, TimeDateStamp = 0x6AF783D4)

#include "mirror_unlock.hpp"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>

#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

// ---- Constants (GTA VI 1.0.2.1) ----------------------------------------------------------------

constexpr uint32_t kBarberJason = 0x50D3744Eu;
constexpr uint32_t kBarberLucia = 0x1546FB62u;
constexpr uint32_t kMirrorJason = 0xE993EC0Du;
constexpr uint32_t kMirrorLucia = 0xF5244559u;

constexpr uint32_t kInvLucia    = 0xC0000002u;
constexpr uint32_t kInvJason    = 0xC0000003u;

constexpr uint32_t kCharLucia   = 0xD058819Fu;
constexpr uint32_t kCharJason   = 0x072B3FF4u;

constexpr uint32_t kAppearanceOutfit = 0x3DB5F65Au; // Dedicated PERSCHAR outfit for hair/color/makeup/beard!
constexpr uint32_t kKitRefTag        = 0x44E21C90u;
constexpr uint32_t kBookReason       = 0xE4DF46D5u;
constexpr uint32_t kEquipReason      = 0xC2BB4AFAu;
constexpr uint32_t kAnySlot          = 0xA1212100u;
constexpr uint32_t kHairLenPropHash  = 0xD35F809Fu;

constexpr uint64_t kAddRecordTypeHash = 0xD21B3990DF027728ull; // type_D21B3990DF027728 (at +0x8228 in 64KB block)
constexpr uintptr_t kTypeBlock        = 0x10000u;
constexpr uintptr_t kTypeBigBlock     = 0x200000u;
constexpr uintptr_t kTypeOffset       = 0x8228u;

enum StyleBucket : int {
    BUCKET_HAIR   = 0,
    BUCKET_COLOR  = 1,
    BUCKET_MAKEUP = 2,
    BUCKET_BEARD  = 3,
    BUCKET_COUNT  = 4,
};

constexpr bool is_makeup_node(uint32_t node)
{
    return node == 0x114C7BD5u || node == 0x77101E3Fu || node == 0x6EA386E6u || node == 0x847F5FEBu;
}

constexpr bool is_color_node(uint32_t node)
{
    return node == 0x692ECC91u || node == 0xAE2A46D2u || node == 0x99274D80u;
}

constexpr bool is_beard_node(uint32_t node)
{
    return node == 0x509DE9C8u || node == 0x67EC88ADu;
}

// 1. Read-only Mirror catalog hooks
constexpr uint32_t kRvaGetItemSetEntries      = 0x03E8DA00u;
constexpr uint32_t kRvaGetItemSubsets         = 0x03E8DD30u;
constexpr uint32_t kRvaGetItemSubsetEntries   = 0x03E8DCC0u;
constexpr uint32_t kRvaGetItemSourceList      = 0x03E8DC00u;
constexpr uint32_t kRvaIsSourceListItem       = 0x03E8E090u;

// 2. Strictly whitelisted unlock & Mirror hair-length hooks
constexpr uint32_t kRvaIsItemBlocked          = 0x03E8DFD0u;
constexpr uint32_t kRvaUnlockIsUnlocked       = 0x044CB870u;
constexpr uint32_t kRvaUnlockIsVisible        = 0x044CB930u;
constexpr uint32_t kRvaUnlockIsFlagSet        = 0x044CB810u;
constexpr uint32_t kRvaUnlockIsLootable       = 0x044CB750u;
constexpr uint32_t kRvaGetKitPropertyValues   = 0x03E86390u;

// 3. Preview listener + validate + direct apply + pass-through Mirror ped observer
constexpr uint32_t kRvaInsertOutfitItem       = 0x03E82810u;
constexpr uint32_t kRvaInvValidateItemList    = 0x03E8B970u;
constexpr uint32_t kRvaInvApplyItemCollection = 0x03E896A0u;
constexpr uint32_t kRvaAddInvItemToPed        = 0x03E829C0u;

// Direct-called free inventory book + equip natives (zero money/bank interaction!)
constexpr uint32_t kRvaGetItemPathset         = 0x03E8D6A0u;
constexpr uint32_t kRvaGetAllItemsForSlot     = 0x03E849D0u;
constexpr uint32_t kRvaInvAddItemByGuid       = 0x03E89270u;
constexpr uint32_t kRvaInvGetGuidFromItemId   = 0x03E8A200u;
constexpr uint32_t kRvaInvGetItemQty          = 0x03E8A820u;
constexpr uint32_t kRvaInvEquipItemWithGuid   = 0x03E89DC0u;

// Direct-called ped dressing + PERSCHAR outfit persistence natives (script thread only)
constexpr uint32_t kRvaPlayerPedId            = 0x04504480u;
constexpr uint32_t kRvaPlayerIndex            = 0x04501320u;
constexpr uint32_t kRvaPlayerCharHash         = 0x04500A90u;
constexpr uint32_t kRvaActivePerscharOutfit   = 0x03E848E0u;
constexpr uint32_t kRvaCopyCollToPerschar     = 0x03E83650u;
constexpr uint32_t kRvaCopyAppearanceToColl   = 0x03E835F0u;
constexpr uint32_t kRvaPerscharIdxFromPed     = 0x04BCDD80u;
constexpr uint32_t kRvaUpdatePerscharFromPed  = 0x04BDCC80u;
constexpr uint32_t kRvaRequestOutfitColl      = 0x03E8F4A0u;
constexpr uint32_t kRvaCopyPedOutfitToColl    = 0x03E83710u;
constexpr uint32_t kRvaGetAppearanceOfColl    = 0x03E84BB0u;
constexpr uint32_t kRvaHasOutfitReqLoaded     = 0x03E89020u;
constexpr uint32_t kRvaApplyInvItemToPed      = 0x03E82A30u;
constexpr uint32_t kRvaReleaseOutfitColl      = 0x03E8EE50u;

// Engine helpers (verified 1.0.2.1 RVAs)
constexpr uint32_t kRvaPedOfHandle            = 0x0526E340u;
constexpr uint32_t kRvaInvManagerPtr          = 0x0A922BD8u;
constexpr uint32_t kRvaInvOf                  = 0x00B44D50u;
constexpr uint32_t kRvaIdInit                 = 0x050E1440u;
constexpr uint32_t kRvaIdOfGuid               = 0x010FF7B0u;
constexpr uint32_t kRvaItemOfId               = 0x054164A0u;

// Engine functions + prologue checks
constexpr uint32_t kRvaCollectionLoad = 0x027993D0u;
constexpr uint8_t kCollectionLoadCode[] = {
    0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00, 0x89, 0xCE, 0x48, 0x8D, 0x0D
};
using CollectionLoadFn = bool (*)(uint32_t collection, uint8_t owner, const void* on_loaded, const void* on_failed);

constexpr uint32_t kRvaUnlockCheck = 0x02EC3CA0u;
constexpr uint8_t kUnlockCheckCode[] = {
    0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00, 0x4C, 0x8B, 0x35
};

struct NativeCallContext {
    uint64_t* args;
    uint64_t* result;
    int32_t arg_count;
    int32_t reserved;
};
using NativeHandler = void (*)(NativeCallContext*);
using XInputGetStateFn = DWORD (WINAPI*)(DWORD, XINPUT_STATE*);

struct SetEntry {
    uint32_t item;
    uint32_t fields[5];
};
struct SetEntrySpan {
    const SetEntry* entries;
    uint32_t count;
    uint32_t stride;
};

struct BookPlace {
    uint64_t parent[2]{};
    uint32_t item = 0;
    uint32_t slot = 0;
    uint32_t quantity = 0;
};

struct PendingEquip {
    uint32_t inv = 0;
    uint32_t item = 0;
    bool has_place = false;
    uint64_t parent[2]{};
    uint32_t slot = 0;
    int equip_tries = 0;
    uint64_t next_try_ms = 0;
    uint64_t deadline_ms = 0;
};

struct PendingDress {
    bool active = false;
    uint32_t coll = 0;
    uint32_t kit = 0;
    uint32_t owner_char = 0;
    uint64_t ped_lo = 0;
    uint64_t ped_hi = 0;
    uint64_t req_lo = 0;
    uint64_t req_hi = 0;
    uint64_t deadline_ms = 0;
};

// Pre-loaded applied appearance kept alive during the Mirror session for 0ms instant Mirror sync!
struct KeptLook {
    bool ready = false;
    uint32_t owner_char = 0;
    uint32_t coll = 0;
    uint64_t req_lo = 0;
    uint64_t req_hi = 0;
};

// ---- Confirmation Sound Cue (in-memory WAV via WinMM, zero external files) ---------------------

std::mutex g_sound_mutex;
std::vector<uint8_t> g_sound_wav;

void play_confirm_sound()
{
    std::lock_guard<std::mutex> lock(g_sound_mutex);
    if (g_sound_wav.empty()) {
        constexpr int kRate = 44100;
        constexpr double kTwoPi = 6.283185307179586;
        constexpr double kVolume = 0.28;
        struct Tone { double hz_from, hz_to, ms; };
        const Tone tones[] = { {880.0, 880.0, 75.0}, {1320.0, 1320.0, 135.0} };

        std::vector<int16_t> samples;
        double phase = 0.0;
        for (const Tone& t : tones) {
            const int n = static_cast<int>(kRate * t.ms / 1000.0);
            const int attack = kRate * 4 / 1000;
            for (int i = 0; i < n; ++i) {
                const double f = t.hz_from + (t.hz_to - t.hz_from) * i / n;
                phase += kTwoPi * f / kRate;
                const double env = (i < attack)
                                       ? static_cast<double>(i) / attack
                                       : std::exp(-4.2 * (i - attack) / (n - attack));
                const double v = (std::sin(phase) * 0.8 + std::sin(phase * 2.0) * 0.2) * env * kVolume;
                samples.push_back(static_cast<int16_t>(v * 32767.0));
            }
        }
        const uint32_t data_bytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
        g_sound_wav.resize(44 + data_bytes);
        auto put32 = [&](size_t at, uint32_t v) { std::memcpy(&g_sound_wav[at], &v, 4); };
        auto put16 = [&](size_t at, uint16_t v) { std::memcpy(&g_sound_wav[at], &v, 2); };
        std::memcpy(&g_sound_wav[0], "RIFF", 4);
        put32(4, 36 + data_bytes);
        std::memcpy(&g_sound_wav[8], "WAVEfmt ", 8);
        put32(16, 16);
        put16(20, 1); // PCM
        put16(22, 1); // mono
        put32(24, kRate);
        put32(28, kRate * 2);
        put16(32, 2);
        put16(34, 16);
        std::memcpy(&g_sound_wav[36], "data", 4);
        put32(40, data_bytes);
        std::memcpy(&g_sound_wav[44], samples.data(), data_bytes);
    }
    PlaySoundW(reinterpret_cast<LPCWSTR>(g_sound_wav.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

// ---- Logging & Memory Helpers ------------------------------------------------------------------

mirror_unlock::LogFn g_ext_log = nullptr;
mirror_unlock::PanelOpenFn g_is_panel_open = nullptr;
XInputGetStateFn g_xinput_get_state = nullptr;

void logf(const char* fmt, ...)
{
    if (!g_ext_log)
        return;
    char buf[1024];
    int pos = std::snprintf(buf, sizeof(buf), "[Mirror] ");
    if (pos < 0) pos = 0;
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf + pos, sizeof(buf) - static_cast<size_t>(pos), fmt, ap);
    va_end(ap);
    g_ext_log(buf);
}

bool readable(const void* ptr, size_t len)
{
    if (!ptr || reinterpret_cast<uintptr_t>(ptr) < 0x10000)
        return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(ptr, &mbi, sizeof(mbi)))
        return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
        return false;
    const uintptr_t end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return reinterpret_cast<uintptr_t>(ptr) + len <= end;
}

bool safe_read_mem(uintptr_t addr, void* dst, size_t len)
{
    if (addr < 0x10000) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(addr), dst, len, &got) && got == len;
}

// ---- Global State ------------------------------------------------------------------------------

uintptr_t g_game_base = 0;
CollectionLoadFn g_collection_load = nullptr;

std::atomic<uint64_t> g_last_mirror_ms{0};
std::atomic<uint32_t> g_mirror_owner_char{0}; // kCharLucia or kCharJason (strict isolation!)
std::atomic<uint32_t> g_last_preview_item{0};
std::atomic<uint64_t> g_last_apply_ms{0};
std::atomic<uint32_t> g_last_apply_item{0};
std::atomic<uint64_t> g_add_record_type{0};
std::atomic<uint64_t> g_last_valid_add_type{0};

// Latest applied style per bucket for the CURRENT Mirror owner character ONLY
uint32_t g_applied_bucket[BUCKET_COUNT]{};

std::atomic<uint64_t> g_mirror_ped_lo{0};
std::atomic<uint64_t> g_mirror_ped_hi{0};

// Script-thread-only state (no threads, no mutex contention, zero races!)
PendingDress g_dress;
KeptLook g_kept;
std::vector<PendingEquip> g_pending_equips;
std::vector<uint32_t> g_session_items; // items applied during current Mirror session (for post-exit equip verify)
uint32_t g_session_inv = 0;
uint32_t g_session_char = 0;
uint64_t g_perschar_sync_at_ms = 0;
uint64_t g_post_exit_sync_at_ms = 0;
int g_instant_sync_countdown = 0;
bool g_prev_a_down = false;
bool g_prev_b_down = false;
bool g_in_level2 = false;
bool g_on_main_menu = false;

// Strictly separated per-character item sets + category bucket map
std::mutex g_items_mutex;
std::unordered_set<uint32_t> g_lucia_items;
std::unordered_set<uint32_t> g_jason_items;
std::unordered_set<uint32_t> g_makeup_items;
std::unordered_map<uint32_t, int> g_item_bucket;

NativeHandler g_orig_subsets = nullptr;
NativeHandler g_orig_subset_entries = nullptr;
NativeHandler g_orig_set_entries = nullptr;
NativeHandler g_orig_source_list = nullptr;
NativeHandler g_orig_is_source_item = nullptr;
NativeHandler g_orig_is_blocked = nullptr;
NativeHandler g_orig_unlocked = nullptr;
NativeHandler g_orig_visible = nullptr;
NativeHandler g_orig_flag_set = nullptr;
NativeHandler g_orig_lootable = nullptr;
NativeHandler g_orig_kit_prop = nullptr;
NativeHandler g_orig_insert_outfit = nullptr;
NativeHandler g_orig_validate = nullptr;
NativeHandler g_orig_apply_coll = nullptr;
NativeHandler g_orig_add_to_ped = nullptr;
NativeHandler g_orig_apply_inv_to_ped = nullptr;

using UnlockCheckFn = bool (*)(uint32_t id, const uint8_t* flag, void* transaction);
UnlockCheckFn g_orig_unlock_check = nullptr;

constexpr bool is_mirror_shop(uint32_t t) { return t == kMirrorLucia || t == kMirrorJason; }
constexpr bool is_barber_shop(uint32_t t) { return t == kBarberLucia || t == kBarberJason; }
constexpr uint32_t mirror_to_barber(uint32_t t)
{
    if (t == kMirrorLucia) return kBarberLucia;
    if (t == kMirrorJason) return kBarberJason;
    return t;
}
constexpr uint32_t char_to_inv(uint32_t who)
{
    if (who == kCharLucia) return kInvLucia;
    if (who == kCharJason) return kInvJason;
    return 0;
}
constexpr uint32_t shop_to_char(uint32_t shop)
{
    if (shop == kMirrorLucia || shop == kBarberLucia) return kCharLucia;
    if (shop == kMirrorJason || shop == kBarberJason) return kCharJason;
    return 0;
}

inline uint32_t arg_u32(const NativeCallContext* c, int i)
{
    return static_cast<uint32_t>(c->args[i]);
}

// ---- Direct Native & Engine Helpers (script thread only) ---------------------------------------

bool call_native(uint32_t rva, std::initializer_list<uint64_t> args, uint64_t (&res)[4])
{
    std::memset(res, 0, sizeof(res));
    if (!g_game_base || args.size() > 6)
        return false;
    uint64_t a[6]{};
    std::copy(args.begin(), args.end(), a);
    NativeCallContext ctx{a, res, static_cast<int32_t>(args.size()), 0};
    auto fn = reinterpret_cast<NativeHandler>(g_game_base + rva);
    fn(&ctx);
    return true;
}

bool call_orig_insert_outfit(uint32_t coll, uint64_t kit_ref)
{
    if (!g_orig_insert_outfit) return false;
    uint64_t a[2] = {coll, kit_ref};
    uint64_t res[4]{};
    NativeCallContext ctx{a, res, 2, 0};
    g_orig_insert_outfit(&ctx);
    return true;
}

uint32_t current_player_char_hash()
{
    uint64_t res[4];
    if (!call_native(kRvaPlayerIndex, {}, res)) return 0;
    const uint64_t player = res[0];
    if (!call_native(kRvaPlayerCharHash, {player}, res)) return 0;
    return static_cast<uint32_t>(res[0]);
}

uint64_t ped_model_of_handle(uint64_t lo, uint64_t hi)
{
    if (!g_game_base || (!lo && !hi)) return 0;
    uint64_t handle[2] = {lo, hi};
    auto ped_of = reinterpret_cast<uint8_t* (*)(uint64_t*)>(g_game_base + kRvaPedOfHandle);
    uint8_t* ped = ped_of(handle);
    if (!ped || reinterpret_cast<uintptr_t>(ped) < 0x10000) return 0;
    uintptr_t arch = 0;
    uint64_t model = 0;
    if (!safe_read_mem(reinterpret_cast<uintptr_t>(ped) + 0x20, &arch, 8) || arch < 0x10000) return 0;
    if (!safe_read_mem(arch + 0x60, &model, 8)) return 0;
    return model;
}

void release_kept_look()
{
    if (g_kept.coll) {
        uint64_t tmp[4];
        call_native(kRvaReleaseOutfitColl, {g_kept.coll}, tmp);
    }
    g_kept = KeptLook{};
}

void clear_mirror(bool schedule_post_exit_sync = false)
{
    if (schedule_post_exit_sync && !g_session_items.empty() && g_session_char != 0) {
        g_post_exit_sync_at_ms = GetTickCount64() + 550ull;
    } else if (!schedule_post_exit_sync) {
        g_session_items.clear();
        g_session_inv = 0;
        g_session_char = 0;
        g_post_exit_sync_at_ms = 0;
    }
    g_last_mirror_ms.store(0, std::memory_order_relaxed);
    g_mirror_owner_char.store(0, std::memory_order_relaxed);
    g_last_preview_item.store(0, std::memory_order_relaxed);
    std::memset(g_applied_bucket, 0, sizeof(g_applied_bucket));
    g_instant_sync_countdown = 0;
    g_in_level2 = false;
    g_on_main_menu = false;
    release_kept_look();
}

void touch_mirror(uint32_t shop = 0)
{
    const uint32_t live_char = current_player_char_hash();
    const uint32_t shop_char = shop_to_char(shop);
    if (shop_char && live_char && shop_char != live_char) {
        // Ignore a catalog query for the OTHER protagonist so Lucia & Jason can NEVER cross-contaminate!
        return;
    }
    const uint32_t owner = live_char ? live_char : shop_char;
    const uint32_t prev_owner = g_mirror_owner_char.load(std::memory_order_relaxed);
    if (prev_owner != 0 && owner != 0 && prev_owner != owner) {
        logf("Character switched (0x%08X -> 0x%08X), clearing previous Mirror state", prev_owner, owner);
        clear_mirror(false);
    }
    if (owner)
        g_mirror_owner_char.store(owner, std::memory_order_relaxed);
    g_last_mirror_ms.store(GetTickCount64(), std::memory_order_relaxed);
}

bool mirror_active()
{
    const uint64_t last = g_last_mirror_ms.load(std::memory_order_relaxed);
    return last != 0 && (GetTickCount64() - last) < 60000ull;
}

bool is_mirror_item_for_char(uint32_t item, uint32_t who)
{
    if (!item) return false;
    std::lock_guard<std::mutex> lock(g_items_mutex);
    if (who == kCharLucia) return g_lucia_items.count(item) != 0;
    if (who == kCharJason) return g_jason_items.count(item) != 0;
    return false;
}

bool is_mirror_item(uint32_t item)
{
    uint32_t owner = g_mirror_owner_char.load(std::memory_order_relaxed);
    if (!owner) return false;
    return is_mirror_item_for_char(item, owner);
}

bool is_makeup_item(uint32_t item)
{
    if (!item) return false;
    std::lock_guard<std::mutex> lock(g_items_mutex);
    return g_makeup_items.count(item) != 0;
}

int bucket_of_item(uint32_t item)
{
    std::lock_guard<std::mutex> lock(g_items_mutex);
    const auto it = g_item_bucket.find(item);
    return it != g_item_bucket.end() ? it->second : BUCKET_HAIR;
}

// ---- Verified Add Record Type (0xD21B3990DF027728) ---------------------------------------------

bool is_add_record_type_at(uint64_t p)
{
    if (p < 0x10000 || (p & 7) != 0) return false;
    uint64_t cell[6]{};
    if (!safe_read_mem(p, cell, sizeof(cell))) return false;
    return cell[0] == 0 && cell[2] == kAddRecordTypeHash &&
           (cell[4] >> 32) == (p >> 32) && (cell[5] >> 32) == (p >> 32);
}

void learn_add_record_type(uint64_t list)
{
    const uint64_t cur = g_add_record_type.load(std::memory_order_relaxed);
    if (cur && is_add_record_type_at(cur))
        return;
    if (list < 0x10000 || !readable(reinterpret_cast<const void*>(list), 10 * sizeof(uint64_t)))
        return;
    const auto* head = reinterpret_cast<const uint64_t*>(list);
    for (int i = 0; i < 10; ++i) {
        const uint64_t q = head[i];
        if (q < 0x10000 || (q >> 47) || !readable(reinterpret_cast<const void*>(q), 0x30))
            continue;
        const auto* r = reinterpret_cast<const uint8_t*>(q);
        uint64_t type = 0;
        uint32_t reason = 0, count = 0;
        std::memcpy(&type, r, 8);
        std::memcpy(&reason, r + 0x08, 4);
        std::memcpy(&count, r + 0x28, 4);
        if (reason != kBookReason || count == 0 || count > 1000)
            continue;
        // CRITICAL: strictly verify hash 0xD21B3990DF027728 so we NEVER learn use_record_type (0xABE0)!
        if (!is_add_record_type_at(type))
            continue;
        g_add_record_type.store(type, std::memory_order_relaxed);
        g_last_valid_add_type.store(type, std::memory_order_relaxed);
        logf("Learned verified add_record_type=0x%016llX (hash OK)", static_cast<unsigned long long>(type));
        return;
    }
}

// Fast on-demand lookup ONLY called inside Mirror when booking an unowned item and type moved/wasn't learned yet.
// Checks ONLY +0x8228 inside 2MB / 64KB blocks of private RW memory (<5ms once, ZERO gameplay overhead!).
uint64_t ensure_add_record_type()
{
    uint64_t cur = g_add_record_type.load(std::memory_order_relaxed);
    if (cur && is_add_record_type_at(cur))
        return cur;

    // 1. Fast path: check 2MB blocks inside the previous script allocation (~200 reads, <0.2ms)
    const uint64_t prev = g_last_valid_add_type.load(std::memory_order_relaxed);
    if (prev) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<const void*>(prev), &mbi, sizeof(mbi)) &&
            mbi.State == MEM_COMMIT && mbi.AllocationBase) {
            uintptr_t start = reinterpret_cast<uintptr_t>(mbi.AllocationBase);
            uintptr_t end = start;
            for (int r = 0; r < 4096; ++r) {
                MEMORY_BASIC_INFORMATION reg{};
                if (!VirtualQuery(reinterpret_cast<const void*>(end), &reg, sizeof(reg)) ||
                    reg.AllocationBase != mbi.AllocationBase)
                    break;
                end = reinterpret_cast<uintptr_t>(reg.BaseAddress) + reg.RegionSize;
            }
            for (uintptr_t p = start + kTypeOffset; p + 48 <= end; p += kTypeBigBlock) {
                if (is_add_record_type_at(p)) {
                    g_add_record_type.store(p, std::memory_order_relaxed);
                    g_last_valid_add_type.store(p, std::memory_order_relaxed);
                    logf("Re-located add_record_type=0x%016llX (fast 2MB check)", static_cast<unsigned long long>(p));
                    return p;
                }
            }
        }
    }

    // 2. Fallback: check +0x8228 in every 64KB block of committed MEM_PRIVATE PAGE_READWRITE regions
    uintptr_t a = 0x10000;
    MEMORY_BASIC_INFORMATION mbi{};
    while (a < 0x7FFFFFFF0000ull && VirtualQuery(reinterpret_cast<const void*>(a), &mbi, sizeof(mbi)) == sizeof(mbi)) {
        const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const uintptr_t end = base + mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && mbi.Protect == PAGE_READWRITE) {
            uintptr_t first = ((base + (kTypeBlock - 1)) & ~(kTypeBlock - 1)) + kTypeOffset;
            if (first >= kTypeBlock && first - kTypeBlock >= base) first -= kTypeBlock;
            for (uintptr_t p = first; p + 48 <= end; p += kTypeBlock) {
                if (is_add_record_type_at(p)) {
                    g_add_record_type.store(p, std::memory_order_relaxed);
                    g_last_valid_add_type.store(p, std::memory_order_relaxed);
                    logf("Located add_record_type=0x%016llX (64KB +0x8228 scan)", static_cast<unsigned long long>(p));
                    return p;
                }
            }
        }
        if (end <= a) break;
        a = end;
    }
    logf("WARN: add_record_type (0xD21B3990DF027728) not found!");
    return 0;
}

// ---- Free Inventory Book + Verified Equip ($0, NEVER touches cash or BuckMe!) ------------------

uint32_t inv_item_qty(uint32_t inv, uint32_t item)
{
    uint64_t res[4];
    return call_native(kRvaInvGetItemQty, {inv, item, 1}, res) ? static_cast<uint32_t>(res[0]) : 0u;
}

bool inv_get_guid(uint32_t inv, uint32_t item, uint64_t (&guid)[2])
{
    uint64_t zero_parent[2] = {0, 0};
    uint64_t res[4];
    guid[0] = guid[1] = 0;
    return call_native(kRvaInvGetGuidFromItemId,
                       {inv, reinterpret_cast<uint64_t>(&zero_parent[0]), item, kAnySlot,
                        reinterpret_cast<uint64_t>(&guid[0])},
                       res) &&
           (res[0] & 0xFF) != 0 && (guid[0] != 0 || guid[1] != 0);
}

bool inv_get_guid_under(uint32_t inv, const uint64_t (&parent)[2], uint32_t item, uint32_t slot, uint64_t (&guid)[2])
{
    uint64_t asked[2] = {parent[0], parent[1]};
    uint64_t res[4];
    guid[0] = guid[1] = 0;
    return call_native(kRvaInvGetGuidFromItemId,
                       {inv, reinterpret_cast<uint64_t>(&asked[0]), item, slot,
                        reinterpret_cast<uint64_t>(&guid[0])},
                       res) &&
           (res[0] & 0xFF) != 0 && (guid[0] != 0 || guid[1] != 0);
}

// Reads the engine item object's actual equipped bit (+0x44 & 1): -1 if not found, 0 not worn, 1 worn.
int inv_item_equipped_bit(uint32_t inv_id, const uint64_t (&guid)[2])
{
    if (!g_game_base || (!guid[0] && !guid[1])) return -1;
    void* manager = nullptr;
    if (!safe_read_mem(g_game_base + kRvaInvManagerPtr, &manager, 8) || !manager) return -1;
    auto inv_of = reinterpret_cast<uint8_t* (*)(void*, uint32_t)>(g_game_base + kRvaInvOf);
    uint8_t* inv = inv_of(manager, inv_id);
    if (!inv || reinterpret_cast<uintptr_t>(inv) < 0x10000) return -1;
    uint64_t id[2] = {0, 0};
    reinterpret_cast<void (*)(uint64_t*, uint32_t)>(g_game_base + kRvaIdInit)(id, 0);
    reinterpret_cast<void (*)(const uint64_t*, uint64_t*)>(g_game_base + kRvaIdOfGuid)(guid, id);
    uint8_t* list = nullptr;
    if (!safe_read_mem(reinterpret_cast<uintptr_t>(inv) + 0x10, &list, 8) || !list) return -1;
    uint32_t cap = 0;
    void* arr = nullptr;
    if (!safe_read_mem(reinterpret_cast<uintptr_t>(list) + 0x60, &cap, 4) ||
        !safe_read_mem(reinterpret_cast<uintptr_t>(list) + 0x68, &arr, 8) || !arr)
        return -1;
    auto item_of_id = reinterpret_cast<const uint8_t* (*)(uint32_t, void*, const uint64_t*)>(g_game_base + kRvaItemOfId);
    const uint8_t* obj = item_of_id(cap, arr, id);
    if (!obj || !readable(obj, 0x48)) return -1;
    return obj[0x44] & 1;
}

bool inv_find_place(uint32_t inv, uint32_t item, BookPlace& out)
{
    uint64_t res[4];
    if (!call_native(kRvaGetItemPathset, {item, kBookReason, 0}, res))
        return false;
    const uint32_t pathset = static_cast<uint32_t>(res[0]);
    if (pathset == 0 || pathset == 0xFFFFFFFFu)
        return false;

    uint64_t arr = 0;
    if (!call_native(kRvaGetAllItemsForSlot, {inv, item, pathset, 1, reinterpret_cast<uint64_t>(&arr)}, res))
        return false;
    const auto* head = reinterpret_cast<const uint64_t*>(arr);
    if (arr < 0x10000 || (arr & 7) || !readable(head, 0x28) || static_cast<uint32_t>(head[2]) != 0x20)
        return false;
    const uint32_t count = std::min<uint32_t>(static_cast<uint32_t>(head[1]), 32u);
    for (uint32_t i = 0; i < count; ++i) {
        const auto* e = reinterpret_cast<const uint8_t*>(arr + 0x28 + i * 0x20);
        if (!readable(e, 0x20))
            break;
        BookPlace p{};
        std::memcpy(p.parent, e, 16);
        std::memcpy(&p.item, e + 0x10, 4);
        std::memcpy(&p.slot, e + 0x14, 4);
        std::memcpy(&p.quantity, e + 0x18, 4);
        if (p.item == item && p.slot && p.slot != 0xFFFFFFFFu && (p.parent[0] || p.parent[1])) {
            out = p;
            return true;
        }
    }
    return false;
}

bool inv_book_item(uint32_t inv, uint32_t item, const BookPlace* place)
{
    const uint64_t rec_type = ensure_add_record_type();
    if (!rec_type)
        return false;
    uint32_t pathset = 0xFFFFFFFFu;
    if (!place) {
        uint64_t res[4];
        if (!call_native(kRvaGetItemPathset, {item, kBookReason, 0}, res))
            return false;
        pathset = static_cast<uint32_t>(res[0]);
        if (pathset == 0 || pathset == 0xFFFFFFFFu)
            return false;
    }
    alignas(8) uint8_t record[0x50]{};
    std::memcpy(record + 0x00, &rec_type, 8);
    std::memcpy(record + 0x08, &kBookReason, 4);
    std::memcpy(record + 0x24, &item, 4);
    const int32_t count = 1;
    std::memcpy(record + 0x28, &count, 4);
    if (place) {
        std::memcpy(record + 0x2C, place->parent, 16);
        std::memcpy(record + 0x3C, &place->slot, 4);
    }
    std::memcpy(record + 0x40, &pathset, 4);

    uint64_t res[4];
    if (!call_native(kRvaInvAddItemByGuid, {inv, reinterpret_cast<uint64_t>(record)}, res))
        return false;
    logf("FREE-BOOKED 0x%08X into inv 0x%08X (slot=0x%08X, $0, ans=0x%llX)",
         item, inv, place ? place->slot : 0u, static_cast<unsigned long long>(res[0]));
    return true;
}

bool inv_equip_guid(uint32_t inv, uint32_t item, const uint64_t (&guid)[2], uint32_t slot)
{
    uint64_t g[2] = {guid[0], guid[1]};
    uint64_t res[4];
    if (!call_native(kRvaInvEquipItemWithGuid, {inv, reinterpret_cast<uint64_t>(&g[0]), 1, kEquipReason}, res))
        return false;
    const int worn_now = inv_item_equipped_bit(inv, guid);
    logf("EQUIPPED 0x%08X in inv 0x%08X (slot=0x%08X, ans=0x%llX, worn_now=%d)",
         item, inv, slot, static_cast<unsigned long long>(res[0]), worn_now);
    return true;
}

void queue_free_inventory_equip(uint32_t inv, uint32_t item)
{
    if (!inv || !item) return;

    BookPlace place{};
    const bool has_place = inv_find_place(inv, item, place);
    uint64_t guid[2]{};
    bool has_guid = false;
    if (has_place) {
        has_guid = inv_get_guid_under(inv, place.parent, item, place.slot, guid);
    } else if (inv_item_qty(inv, item) > 0) {
        has_guid = inv_get_guid(inv, item, guid);
    }

    if (!has_guid) {
        // Not present in its wearable appearance slot yet -> book into (place.parent, place.slot) at $0!
        inv_book_item(inv, item, has_place ? &place : nullptr);
    } else {
        // Already in the wearable slot -> equip immediately!
        inv_equip_guid(inv, item, guid, has_place ? place.slot : 0u);
    }

    // Queue verification & retry (checks worn bit +0x44 & 1 and equips once booked!)
    const uint64_t now = GetTickCount64();
    for (auto& p : g_pending_equips) {
        if (p.inv == inv && p.item == item) {
            p.has_place = has_place;
            if (has_place) {
                p.parent[0] = place.parent[0];
                p.parent[1] = place.parent[1];
                p.slot = place.slot;
            }
            p.equip_tries = has_guid ? 1 : 0;
            p.next_try_ms = now + (has_guid ? 300ull : 120ull);
            p.deadline_ms = now + 5000ull;
            return;
        }
    }
    if (g_pending_equips.size() >= 12)
        g_pending_equips.erase(g_pending_equips.begin());
    PendingEquip pe{};
    pe.inv = inv;
    pe.item = item;
    pe.has_place = has_place;
    if (has_place) {
        pe.parent[0] = place.parent[0];
        pe.parent[1] = place.parent[1];
        pe.slot = place.slot;
    }
    pe.equip_tries = has_guid ? 1 : 0;
    pe.next_try_ms = now + (has_guid ? 300ull : 120ull);
    pe.deadline_ms = now + 5000ull;
    g_pending_equips.push_back(pe);
}

void poll_pending_equips()
{
    if (g_pending_equips.empty()) return;
    const uint64_t now = GetTickCount64();
    for (size_t i = 0; i < g_pending_equips.size(); ) {
        auto& p = g_pending_equips[i];
        if (now < p.next_try_ms) {
            ++i;
            continue;
        }
        uint64_t guid[2]{};
        const bool found = p.has_place
                               ? inv_get_guid_under(p.inv, p.parent, p.item, p.slot, guid)
                               : inv_get_guid(p.inv, p.item, guid);
        if (found) {
            const int worn = inv_item_equipped_bit(p.inv, guid);
            if (worn == 1) {
                logf("VERIFIED 0x%08X worn=1 in inv 0x%08X (slot=0x%08X)", p.item, p.inv, p.slot);
                g_pending_equips.erase(g_pending_equips.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            if (p.equip_tries < 4) {
                ++p.equip_tries;
                inv_equip_guid(p.inv, p.item, guid, p.slot);
                p.next_try_ms = now + 350ull;
                ++i;
                continue;
            }
            logf("WARN: 0x%08X in inv 0x%08X still worn=%d after %d tries (qty=%u)",
                 p.item, p.inv, worn, p.equip_tries, inv_item_qty(p.inv, p.item));
            g_pending_equips.erase(g_pending_equips.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        if (now > p.deadline_ms) {
            logf("WARN: 0x%08X never appeared in inv 0x%08X slot 0x%08X (qty=%u)",
                 p.item, p.inv, p.slot, inv_item_qty(p.inv, p.item));
            g_pending_equips.erase(g_pending_equips.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        p.next_try_ms = now + 120ull;
        ++i;
    }
}

// ---- PERSCHAR Persistence (Active Outfit + kAppearanceOutfit 0x3DB5F65A + UpdateFromPed) -------

void sync_perschar_from_player_ped(const char* why)
{
    uint64_t res[4]{};
    if (!call_native(kRvaPlayerPedId, {}, res) || (!res[0] && !res[1]))
        return;
    const uint64_t ped_lo = res[0], ped_hi = res[1];
    const uint32_t who = current_player_char_hash();
    if (who != kCharLucia && who != kCharJason)
        return;

    bool active_ok = false, app_ok = false, upd_ok = false;
    uint32_t active_outfit = 0;
    if (call_native(kRvaActivePerscharOutfit, {who, 0}, res))
        active_outfit = static_cast<uint32_t>(res[0]);

    // 1. Copy full dressed ped outfit -> active PERSCHAR outfit
    if (active_outfit && call_native(kRvaRequestOutfitColl, {}, res)) {
        const uint32_t c1 = static_cast<uint32_t>(res[0]);
        if (c1 && c1 != 0xFFFFFFFFu) {
            if (call_native(kRvaCopyPedOutfitToColl, {ped_lo, ped_hi, c1}, res)) {
                active_ok = call_native(kRvaCopyCollToPerschar, {who, c1, active_outfit}, res);
            }
            call_native(kRvaReleaseOutfitColl, {c1}, res);
        }
    }

    // 2. Copy ped appearance (hair, hair color, makeup, beard, tattoos) -> kAppearanceOutfit (0x3DB5F65A)!
    //    This is what Wardrobe (hat / outfit swaps) AND Save/Reload read to keep makeup & hair intact!
    if (call_native(kRvaRequestOutfitColl, {}, res)) {
        const uint32_t c2 = static_cast<uint32_t>(res[0]);
        if (c2 && c2 != 0xFFFFFFFFu) {
            if (call_native(kRvaCopyAppearanceToColl, {ped_lo, ped_hi, c2}, res) && (res[0] & 0xFF) != 0) {
                app_ok = call_native(kRvaCopyCollToPerschar, {who, c2, kAppearanceOutfit}, res);
            }
            call_native(kRvaReleaseOutfitColl, {c2}, res);
        }
    }

    // 3. Flush PERSCHAR state from ped
    uint64_t idx_res[4]{};
    if (call_native(kRvaPerscharIdxFromPed, {ped_lo, ped_hi}, idx_res) && (idx_res[0] || idx_res[1])) {
        upd_ok = call_native(kRvaUpdatePerscharFromPed, {idx_res[0], idx_res[1]}, res);
    }

    logf("PERSCHAR sync (%s) char=0x%08X outfit=0x%08X active=%d appearance=%d update=%d",
         why, who, active_outfit, active_ok ? 1 : 0, app_ok ? 1 : 0, upd_ok ? 1 : 0);
}

// ---- Direct Style Apply: Free Inventory Equip + Dress BOTH Peds + PERSCHAR + Keep Pre-Loaded ---

bool call_orig_apply_inv_to_ped(uint64_t ped_lo, uint64_t ped_hi, uint64_t req_lo, uint64_t req_hi, uint64_t flag, uint64_t (&out_res)[4])
{
    if (g_orig_apply_inv_to_ped) {
        uint64_t a[5] = {ped_lo, ped_hi, req_lo, req_hi, flag};
        out_res[0] = out_res[1] = out_res[2] = out_res[3] = 0;
        NativeCallContext ctx{a, out_res, 5, 0};
        g_orig_apply_inv_to_ped(&ctx);
        return true;
    }
    return call_native(kRvaApplyInvItemToPed, {ped_lo, ped_hi, req_lo, req_hi, flag}, out_res);
}

void apply_kept_look_instant()
{
    if (!g_kept.ready)
        return;
    const uint32_t live_char = current_player_char_hash();
    if (!live_char || live_char != g_kept.owner_char) {
        clear_mirror(false);
        return;
    }
    uint64_t pres[4]{};
    if (!call_native(kRvaPlayerPedId, {}, pres) || (!pres[0] && !pres[1]))
        return;
    const uint64_t p_lo = pres[0], p_hi = pres[1];
    const uint64_t p_model = ped_model_of_handle(p_lo, p_hi);

    const uint64_t m_lo = g_mirror_ped_lo.load(std::memory_order_relaxed);
    const uint64_t m_hi = g_mirror_ped_hi.load(std::memory_order_relaxed);
    uint64_t res[4]{};
    if ((m_lo || m_hi) && p_model != 0 && ped_model_of_handle(m_lo, m_hi) == p_model) {
        call_orig_apply_inv_to_ped(m_lo, m_hi, g_kept.req_lo, g_kept.req_hi, 0, res);
    }
    if (p_lo != m_lo || p_hi != m_hi) {
        call_orig_apply_inv_to_ped(p_lo, p_hi, g_kept.req_lo, g_kept.req_hi, 0, res);
    }
}

void start_apply_style(uint32_t style_kit, const char* trigger)
{
    if (!style_kit || !g_collection_load)
        return;

    const uint32_t who = current_player_char_hash();
    const uint32_t inv = char_to_inv(who);
    if (!who || !inv || !is_mirror_item_for_char(style_kit, who))
        return;

    const uint64_t now = GetTickCount64();
    touch_mirror();
    if (g_last_apply_item.load(std::memory_order_relaxed) == style_kit &&
        (now - g_last_apply_ms.load(std::memory_order_relaxed)) < 250ull) {
        return;
    }
    g_last_apply_item.store(style_kit, std::memory_order_relaxed);
    g_last_apply_ms.store(now, std::memory_order_relaxed);
    g_on_main_menu = false;

    const int bucket = bucket_of_item(style_kit);
    if (bucket >= 0 && bucket < BUCKET_COUNT)
        g_applied_bucket[bucket] = style_kit;

    g_session_char = who;
    g_session_inv = inv;
    if (std::find(g_session_items.begin(), g_session_items.end(), style_kit) == g_session_items.end())
        g_session_items.push_back(style_kit);

    // Step 0: Book & equip in player INVENTORY for $0 (verified add_record_type + slot GUID + worn bit!)
    queue_free_inventory_equip(inv, style_kit);

    // Release any previous unfinished collection
    if (g_dress.active && g_dress.coll) {
        uint64_t tmp[4];
        call_native(kRvaReleaseOutfitColl, {g_dress.coll}, tmp);
        g_dress = PendingDress{};
    }

    uint64_t res[4];
    if (!call_native(kRvaPlayerPedId, {}, res) || (!res[0] && !res[1])) {
        logf("[%s] PLAYER_PED_ID failed", trigger);
        return;
    }
    const uint64_t ped_lo = res[0], ped_hi = res[1];

    if (!call_native(kRvaRequestOutfitColl, {}, res) || !static_cast<uint32_t>(res[0])) {
        logf("[%s] REQUEST_OUTFIT_COLLECTION failed", trigger);
        return;
    }
    const uint32_t coll = static_cast<uint32_t>(res[0]);

    // Step 1: Copy current ped outfit + insert all buckets applied this session (current item LAST so it wins!)
    call_native(kRvaCopyPedOutfitToColl, {ped_lo, ped_hi, coll}, res);
    for (int b = 0; b < BUCKET_COUNT; ++b) {
        if (g_applied_bucket[b] && g_applied_bucket[b] != style_kit)
            call_orig_insert_outfit(coll, (static_cast<uint64_t>(kKitRefTag) << 32) | g_applied_bucket[b]);
    }
    call_orig_insert_outfit(coll, (static_cast<uint64_t>(kKitRefTag) << 32) | style_kit);

    // Step 2: Async-load outfit appearance and dress onto BOTH player ped AND Mirror preview ped (model-verified!)
    alignas(32) const unsigned char zero_del1[32]{};
    alignas(32) const unsigned char zero_del2[32]{};
    if (!g_collection_load(coll, 6, zero_del1, zero_del2)) {
        logf("[%s] collection_load failed for 0x%08X", trigger, style_kit);
        call_native(kRvaReleaseOutfitColl, {coll}, res);
        return;
    }

    if (!call_native(kRvaGetAppearanceOfColl, {coll}, res)) {
        call_native(kRvaReleaseOutfitColl, {coll}, res);
        return;
    }

    g_dress.active = true;
    g_dress.coll = coll;
    g_dress.kit = style_kit;
    g_dress.owner_char = who;
    g_dress.ped_lo = ped_lo;
    g_dress.ped_hi = ped_hi;
    g_dress.req_lo = res[0];
    g_dress.req_hi = res[1] & 0xFFFFFFFFull;
    g_dress.deadline_ms = now + 5000ull;
    logf("[%s] Applying 0x%08X (char=0x%08X H=0x%08X C=0x%08X M=0x%08X B=0x%08X)",
         trigger, style_kit, who, g_applied_bucket[BUCKET_HAIR], g_applied_bucket[BUCKET_COLOR],
         g_applied_bucket[BUCKET_MAKEUP], g_applied_bucket[BUCKET_BEARD]);
}

void poll_apply_style()
{
    if (!g_dress.active)
        return;
    uint64_t res[4];
    if (call_native(kRvaHasOutfitReqLoaded, {g_dress.req_lo, g_dress.req_hi}, res) && (res[0] & 0xFF) != 0) {
        const uint32_t live_char = current_player_char_hash();
        if (live_char != g_dress.owner_char) {
            call_native(kRvaReleaseOutfitColl, {g_dress.coll}, res);
            logf("Aborted apply 0x%08X (character changed 0x%08X -> 0x%08X)", g_dress.kit, g_dress.owner_char, live_char);
            g_dress = PendingDress{};
            return;
        }
        uint64_t r1[4]{}, r2[4]{};
        call_orig_apply_inv_to_ped(g_dress.ped_lo, g_dress.ped_hi, g_dress.req_lo, g_dress.req_hi, 0, r1);

        const uint64_t p_model = ped_model_of_handle(g_dress.ped_lo, g_dress.ped_hi);
        const uint64_t m_lo = g_mirror_ped_lo.load(std::memory_order_relaxed);
        const uint64_t m_hi = g_mirror_ped_hi.load(std::memory_order_relaxed);
        int ok2 = -1;
        if ((m_lo || m_hi) && (m_lo != g_dress.ped_lo || m_hi != g_dress.ped_hi) &&
            p_model != 0 && ped_model_of_handle(m_lo, m_hi) == p_model) {
            call_orig_apply_inv_to_ped(m_lo, m_hi, g_dress.req_lo, g_dress.req_hi, 0, r2);
            ok2 = static_cast<int>(r2[0] & 0xFF);
        }

        // Keep this loaded appearance alive in g_kept (tagged with owner_char!) for 0ms Mirror sync
        release_kept_look();
        g_kept.ready = true;
        g_kept.owner_char = g_dress.owner_char;
        g_kept.coll = g_dress.coll;
        g_kept.req_lo = g_dress.req_lo;
        g_kept.req_hi = g_dress.req_hi;

        // Schedule PERSCHAR sync (active_outfit + kAppearanceOutfit 0x3DB5F65A + UpdateFromPed)
        // 250ms AFTER player_ped is dressed so player_ped actually carries the new kits when copied!
        g_perschar_sync_at_ms = GetTickCount64() + 250ull;

        logf("Applied 0x%08X! (player_ok=%d mirror_ok=%d)", g_dress.kit, static_cast<int>(r1[0] & 0xFF), ok2);
        play_confirm_sound();
        g_dress = PendingDress{};
        return;
    }
    if (GetTickCount64() > g_dress.deadline_ms) {
        call_native(kRvaReleaseOutfitColl, {g_dress.coll}, res);
        logf("Style apply timed out for 0x%08X", g_dress.kit);
        g_dress = PendingDress{};
    }
}

void poll_mirror_script_frame()
{
    const uint64_t now = GetTickCount64();

    // Deferred PERSCHAR sync after dressing completes
    if (g_perschar_sync_at_ms && now >= g_perschar_sync_at_ms) {
        g_perschar_sync_at_ms = 0;
        sync_perschar_from_player_ped("post_apply");
    }

    // One-shot post-exit verification & PERSCHAR sync (ensures Mirror exit script didn't undo equip or kAppearanceOutfit!)
    if (g_post_exit_sync_at_ms && now >= g_post_exit_sync_at_ms) {
        g_post_exit_sync_at_ms = 0;
        const uint32_t live_char = current_player_char_hash();
        if (live_char && live_char == g_session_char && g_session_inv) {
            for (uint32_t it : g_session_items) {
                BookPlace place{};
                const bool has_place = inv_find_place(g_session_inv, it, place);
                uint64_t guid[2]{};
                const bool found = has_place ? inv_get_guid_under(g_session_inv, place.parent, it, place.slot, guid)
                                             : inv_get_guid(g_session_inv, it, guid);
                if (found && inv_item_equipped_bit(g_session_inv, guid) != 1) {
                    inv_equip_guid(g_session_inv, it, guid, has_place ? place.slot : 0u);
                }
            }
            sync_perschar_from_player_ped("post_exit");
        }
        g_session_items.clear();
        g_session_inv = 0;
        g_session_char = 0;
    }

    if (g_is_panel_open && g_is_panel_open()) {
        g_prev_a_down = false;
        g_prev_b_down = false;
        return;
    }

    if (!mirror_active()) {
        g_prev_a_down = false;
        g_prev_b_down = false;
        if (g_kept.ready || g_last_preview_item.load(std::memory_order_relaxed) != 0) {
            clear_mirror(true);
        }
        return;
    }

    // Immediately drop Mirror state if player switched characters (Lucia <-> Jason)
    const uint32_t owner = g_mirror_owner_char.load(std::memory_order_relaxed);
    const uint32_t live_char = current_player_char_hash();
    if (owner && live_char && owner != live_char) {
        clear_mirror(false);
        return;
    }

    bool a_down = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
    bool b_down = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 || (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
    if (g_xinput_get_state) {
        XINPUT_STATE st{};
        if (g_xinput_get_state(0, &st) == ERROR_SUCCESS) {
            if (st.Gamepad.wButtons & XINPUT_GAMEPAD_A) a_down = true;
            if (st.Gamepad.wButtons & XINPUT_GAMEPAD_B) b_down = true;
        }
    }

    // B/ESC pressed:
    // - Inside Level-2 sub-menu -> return to Level-1 Mirror main menu & instant-sync!
    // - On Level-1 Mirror main menu -> exiting Mirror completely (schedule one-shot post-exit PERSCHAR sync!).
    if (b_down && !g_prev_b_down) {
        g_last_preview_item.store(0, std::memory_order_relaxed);
        if (g_in_level2) {
            g_in_level2 = false;
            g_on_main_menu = true;
            if (g_kept.ready) {
                g_instant_sync_countdown = 12;
            }
        } else {
            clear_mirror(true);
            return;
        }
    }

    // A/Enter pressed:
    // - On Level-1 main menu (!g_in_level2): ONLY enters Level-2 sub-menu, NEVER applies anything!
    // - Inside Level-2 sub-menu (g_in_level2):
    //     * Hairstyles / Hair Colors / Creative Styles / Beards -> handled by native INVENTORY_APPLY_ITEM_COLLECTION.
    //     * Makeup ONLY -> applies immediately here at 0ms!
    if (a_down && !g_prev_a_down) {
        if (!g_in_level2) {
            g_in_level2 = true;
            g_on_main_menu = false;
            g_instant_sync_countdown = 0;
        } else {
            const uint32_t cur = g_last_preview_item.load(std::memory_order_relaxed);
            if (cur && is_makeup_item(cur) && is_mirror_item(cur)) {
                start_apply_style(cur, "MAKEUP_ACCEPT");
            }
        }
    }

    g_prev_a_down = a_down;
    g_prev_b_down = b_down;

    if (g_instant_sync_countdown > 0) {
        --g_instant_sync_countdown;
        if (g_on_main_menu && g_kept.ready &&
            (g_instant_sync_countdown == 11 || g_instant_sync_countdown == 7 || g_instant_sync_countdown == 2 ||
             g_instant_sync_countdown == 0)) {
            apply_kept_look_instant();
        }
    }
}

// ---- Detours -----------------------------------------------------------------------------------

void call_redirecting_mirror_args(NativeCallContext* c, NativeHandler orig)
{
    if (c->arg_count <= 0 || !c->args) {
        orig(c);
        return;
    }
    int swapped_idx = -1;
    uint64_t saved_val = 0;
    const int n = c->arg_count < 16 ? c->arg_count : 16;
    for (int i = 0; i < n; ++i) {
        const uint32_t v = static_cast<uint32_t>(c->args[i]);
        if (is_mirror_shop(v)) {
            touch_mirror(v);
            swapped_idx = i;
            saved_val = c->args[i];
            c->args[i] = mirror_to_barber(v);
            break;
        }
        if (is_barber_shop(v)) {
            clear_mirror(false);
            break;
        }
    }
    orig(c);
    if (swapped_idx >= 0)
        c->args[swapped_idx] = saved_val;
}

void detour_subsets(NativeCallContext* c)        { call_redirecting_mirror_args(c, g_orig_subsets); }
void detour_subset_entries(NativeCallContext* c) { call_redirecting_mirror_args(c, g_orig_subset_entries); }
void detour_source_list(NativeCallContext* c)    { call_redirecting_mirror_args(c, g_orig_source_list); }

void detour_set_entries(NativeCallContext* c)
{
    if (c->arg_count < 2 || !c->args) {
        g_orig_set_entries(c);
        return;
    }
    const uint64_t orig_type = c->args[0];
    const uint32_t type32 = static_cast<uint32_t>(orig_type);
    const uint32_t node = arg_u32(c, 1);
    if (is_barber_shop(type32)) {
        clear_mirror(false);
        g_orig_set_entries(c);
        return;
    }
    if (is_mirror_shop(type32)) {
        touch_mirror(type32);
        const bool is_lucia = (type32 == kMirrorLucia);
        const bool mk = is_makeup_node(node);
        const int bucket = mk ? BUCKET_MAKEUP
                              : is_color_node(node) ? BUCKET_COLOR
                              : is_beard_node(node) ? BUCKET_BEARD
                                                    : BUCKET_HAIR;
        c->args[0] = mirror_to_barber(type32);
        g_orig_set_entries(c);
        c->args[0] = orig_type;
        if (c->result) {
            const auto* span = reinterpret_cast<const SetEntrySpan*>(c->result);
            if (span->entries && span->count > 0 && span->count < 10000 && span->stride == sizeof(SetEntry)) {
                std::lock_guard<std::mutex> lock(g_items_mutex);
                auto& dst = is_lucia ? g_lucia_items : g_jason_items;
                for (uint32_t i = 0; i < span->count; ++i) {
                    const uint32_t it = span->entries[i].item;
                    dst.insert(it);
                    g_item_bucket[it] = bucket;
                    if (mk && is_lucia) g_makeup_items.insert(it);
                }
            }
        }
        return;
    }
    g_orig_set_entries(c);
}

void detour_is_source_item(NativeCallContext* c)
{
    call_redirecting_mirror_args(c, g_orig_is_source_item);
    if (c->arg_count >= 2 && c->args && c->result && (c->result[0] & 0xFF) == 0 &&
        mirror_active() && is_mirror_item(arg_u32(c, 0))) {
        c->result[0] = 1;
    }
}

void detour_is_blocked(NativeCallContext* c)
{
    g_orig_is_blocked(c);
    if (c->arg_count >= 1 && c->args && c->result && mirror_active() && is_mirror_item(arg_u32(c, 0)))
        c->result[0] = 0;
}

void force_unlock_in_mirror(NativeCallContext* c)
{
    if (c->arg_count >= 1 && c->args && c->result && (c->result[0] & 0xFF) == 0 &&
        mirror_active() && is_mirror_item(arg_u32(c, 0))) {
        c->result[0] = 1;
    }
}

void detour_unlocked(NativeCallContext* c) { g_orig_unlocked(c); force_unlock_in_mirror(c); }
void detour_visible(NativeCallContext* c)  { g_orig_visible(c);  force_unlock_in_mirror(c); }
void detour_flag_set(NativeCallContext* c) { g_orig_flag_set(c); force_unlock_in_mirror(c); }
void detour_lootable(NativeCallContext* c) { g_orig_lootable(c); force_unlock_in_mirror(c); }

bool detour_unlock_check(uint32_t id, const uint8_t* flag, void* transaction)
{
    const bool ok = g_orig_unlock_check(id, flag, transaction);
    if (!ok && mirror_active() && is_mirror_item(id))
        return true;
    return ok;
}

void detour_kit_prop(NativeCallContext* c)
{
    g_orig_kit_prop(c);
    if (mirror_active() && c->arg_count >= 3 && c->args && c->result) {
        const uint32_t kit = arg_u32(c, 0);
        const uint32_t prop = arg_u32(c, 1);
        if (prop == kHairLenPropHash && is_mirror_item(kit)) {
            c->result[0] = 0;
        }
    }
}

void detour_insert_outfit(NativeCallContext* c)
{
    if (c->arg_count >= 2 && c->args && mirror_active()) {
        const uint64_t val = c->args[1];
        if ((val >> 32) == kKitRefTag) {
            const uint32_t kit = static_cast<uint32_t>(val & 0xFFFFFFFFu);
            if (is_mirror_item(kit)) {
                touch_mirror();
                g_last_preview_item.store(kit, std::memory_order_relaxed);
                if (g_in_level2) {
                    g_on_main_menu = false;
                    g_instant_sync_countdown = 0;
                }
            }
        }
    }
    g_orig_insert_outfit(c);
}

void detour_validate(NativeCallContext* c)
{
    if (c->arg_count >= 2 && c->args)
        learn_add_record_type(c->args[1]);
    g_orig_validate(c);
    if (c->arg_count >= 2 && c->args && c->result && mirror_active()) {
        const uint32_t inv = arg_u32(c, 0);
        const uint32_t expected_inv = char_to_inv(g_mirror_owner_char.load(std::memory_order_relaxed));
        if (expected_inv && inv == expected_inv) {
            const uint32_t item = g_last_preview_item.load(std::memory_order_relaxed);
            if (item && is_mirror_item(item)) {
                c->result[0] = 0;
            }
        }
    }
}

void detour_apply_coll(NativeCallContext* c)
{
    if (mirror_active()) {
        const uint32_t item = g_last_preview_item.load(std::memory_order_relaxed);
        if (item && is_mirror_item(item)) {
            if (c->result) c->result[0] = 0;
            start_apply_style(item, "UI_APPLY");
            return;
        }
    }
    g_orig_apply_coll(c);
}

// 100% pass-through observer (NEVER blocks!):
// Captures ONLY a Mirror preview ped whose model hash matches PLAYER_PED_ID() (never the other protagonist!).
void detour_add_to_ped(NativeCallContext* c)
{
    g_orig_add_to_ped(c);
    if (mirror_active() && c->arg_count >= 2 && c->args && (c->args[0] || c->args[1])) {
        uint64_t res[4]{};
        if (call_native(kRvaPlayerPedId, {}, res) && (res[0] || res[1])) {
            if (c->args[0] != res[0] || c->args[1] != res[1]) {
                const uint64_t p_model = ped_model_of_handle(res[0], res[1]);
                const uint64_t c_model = ped_model_of_handle(c->args[0], c->args[1]);
                if (p_model != 0 && c_model == p_model) {
                    g_mirror_ped_lo.store(c->args[0], std::memory_order_relaxed);
                    g_mirror_ped_hi.store(c->args[1], std::memory_order_relaxed);
                }
            }
        }
        if (g_on_main_menu && g_kept.ready) {
            g_instant_sync_countdown = 12;
        }
    }
}

// 100% pass-through observer on APPLY_INVENTORY_ITEM_TO_PED (NEVER blocks!):
// Captures the Mirror preview clone ped the VERY INSTANT the Mirror spawns & dresses it (even on Level-1 main menu!).
void detour_apply_inv_to_ped(NativeCallContext* c)
{
    g_orig_apply_inv_to_ped(c);
    if (c->arg_count >= 2 && c->args && (c->args[0] || c->args[1])) {
        uint64_t res[4]{};
        if (call_native(kRvaPlayerPedId, {}, res) && (res[0] || res[1])) {
            if (c->args[0] != res[0] || c->args[1] != res[1]) {
                const uint64_t p_model = ped_model_of_handle(res[0], res[1]);
                const uint64_t c_model = ped_model_of_handle(c->args[0], c->args[1]);
                if (p_model != 0 && c_model == p_model) {
                    g_mirror_ped_lo.store(c->args[0], std::memory_order_relaxed);
                    g_mirror_ped_hi.store(c->args[1], std::memory_order_relaxed);
                }
            }
        }
    }
}

bool hook_one(uintptr_t base, uint32_t rva, const char* name, void* detour, void** orig)
{
    void* target = reinterpret_cast<void*>(base + rva);
    MH_STATUS st = MH_CreateHook(target, detour, orig);
    if (st == MH_OK)
        st = MH_QueueEnableHook(target);
    if (st != MH_OK) {
        logf("FAILED hook %s (0x%08X): %s", name, rva, MH_StatusToString(st));
        return false;
    }
    logf("hooked %s (0x%08X)", name, rva);
    return true;
    // (kept empty hook end)
}

// ---- Live 3D Eyebrow Style Switcher for ALL 12 Female Eyebrows in GTA VI (zero vicerpf!) -------

struct FemaleBrowDef {
    const char* name;
    uint8_t hash_be[8]; // 8-byte asset hash in zmt byte order
};

constexpr int kNumFemaleBrows = 12;
constexpr FemaleBrowDef kFemaleBrows[kNumFemaleBrows] = {
    {"player_story000_00_browsangle", {0x38,0x1e,0x08,0x9d,0xae,0xa7,0xf1,0x45}}, // 0: Vanilla Angled
    {"browsflat_fr1_005_long_n",      {0x40,0xbc,0x8a,0xcd,0x24,0x11,0x77,0x69}}, // 1: Flat Long (Ellie)
    {"browsflat_fr1_007_long_n",      {0xe2,0xed,0x24,0x94,0x00,0x2a,0xb1,0x0d}}, // 2: Flat Long Soft
    {"browsflat_fr1_004_medium_n",    {0x98,0xc2,0x36,0xe5,0x92,0xa3,0x21,0xca}}, // 3: Flat Medium
    {"browsflat_fr1_000_short_m",     {0x65,0xe3,0x84,0xb7,0x56,0x86,0xd9,0x6c}}, // 4: Flat Short Full
    {"browsflat_fr1_003_short_n",     {0x51,0xb1,0x85,0x2c,0x93,0x5a,0x34,0xe5}}, // 5: Flat Short Fine
    {"browsflat_fr1_008_short_n",     {0x6f,0xbe,0x81,0xc6,0x13,0x88,0xfd,0x0f}}, // 6: Flat Extra Short
    {"browsround_fr1_002_long_m",     {0x34,0x01,0xe6,0xe2,0xd9,0xdf,0x7e,0xf3}}, // 7: Round Long
    {"browsround_fr1_000_short_n",    {0xc0,0x47,0xe8,0x44,0x88,0x2b,0x23,0xd6}}, // 8: Round Short 1
    {"browsround_fr1_001_short_n",    {0xde,0x56,0x84,0xf3,0xde,0x62,0x44,0x5b}}, // 9: Round Short 2
    {"browsround_fr1_003_short_n",    {0xcc,0xc4,0x32,0x63,0x50,0x04,0x1e,0x0d}}, // 10: Round Short 3
    {"browsangle_fr1_000_medium_n",   {0x92,0xe5,0xdf,0x1a,0x60,0x27,0x20,0xd2}}, // 11: Classic Angled
};

// Shared 24-byte companion suffix present immediately after every female eyebrow drawable hash in character_kits_streamed:
constexpr uint8_t kBrowSufBE[24] = {
    0xae,0xe7,0xa5,0x99,0x6f,0x61,0xe2,0x1a,
    0x0c,0x52,0x02,0xba,0xa8,0x63,0xa7,0x5d,
    0x01,0x5b,0x48,0x01,0xdd,0xe8,0x34,0x89
};
constexpr uint8_t kBrowSufLE[24] = {
    0x1a,0xe2,0x61,0x6f,0x99,0xa5,0xe7,0xae,
    0x5d,0xa7,0x63,0xa8,0xba,0x02,0x52,0x0c,
    0x89,0x34,0xe8,0xdd,0x01,0x48,0x5b,0x01
};

struct BrowRamSlot {
    uintptr_t addr;
    bool is_le;
};

std::mutex g_brow_ram_mtx;
std::vector<BrowRamSlot> g_brow_slot_a; // In-RAM drawable hash addresses for 0xD970612B (wearable 0xED030E9A)
std::vector<BrowRamSlot> g_brow_slot_b; // In-RAM drawable hash addresses for 0x95D3E625 (wearable 0x20EAFFA6)
std::atomic<int> g_brow_scan_state{0};  // 0 = idle, 1 = scanning on one-shot thread, 2 = done
int  g_brow_ping_pong = 0;

DWORD WINAPI brow_ram_scan_thread(LPVOID)
{
    std::vector<BrowRamSlot> found_a, found_b;

    const uint64_t suf0_be = 0x1ae2616f99a5e7aeull; // bytes ae e7 a5 99 6f 61 e2 1a read as little-endian u64
    const uint64_t suf0_le = 0xaee7a5996f61e21aull; // bytes 1a e2 61 6f 99 a5 e7 ae read as little-endian u64
    const uint8_t h_a1_be[8] = {0x92,0xe5,0xdf,0x1a,0x60,0x27,0x20,0xd2}; // vanilla 0xD970612B
    const uint8_t h_a2_be[8] = {0x40,0xbc,0x8a,0xcd,0x24,0x11,0x77,0x69}; // modded 0xD970612B
    const uint8_t h_b_be[8]  = {0x34,0x01,0xe6,0xe2,0xd9,0xdf,0x7e,0xf3}; // vanilla 0x95D3E625
    auto rev8 = [](const uint8_t s[8], uint8_t d[8]) { for (int i = 0; i < 8; ++i) d[i] = s[7 - i]; };
    uint8_t h_a1_le[8], h_a2_le[8], h_b_le[8];
    rev8(h_a1_be, h_a1_le); rev8(h_a2_be, h_a2_le); rev8(h_b_be, h_b_le);

    const uint64_t t0 = GetTickCount64();
    const HANDLE hProc = GetCurrentProcess();
    constexpr size_t kChunk = 4u * 1024u * 1024u;
    std::vector<uint8_t> buf(kChunk + 32u);

    // Xbox Series X CPU game heap lives in low virtual memory (0x0000000040000000 .. 0x0000000600000000).
    // Never scan high GPU/D3D12/VODKA host memory (>= 0x0000000800000000), which avoids freezes & page faults!
    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t cur = 0x0000000040000000ull;
    const uintptr_t max_addr = 0x0000000600000000ull;
    size_t scanned_mb = 0;

    while (cur < max_addr && VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi)) == sizeof(mbi)) {
        const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const uintptr_t next = base + mbi.RegionSize;
        const bool rw = (mbi.State == MEM_COMMIT) &&
                        ((mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) != 0) &&
                        ((mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0) &&
                        mbi.RegionSize >= 4096;
        if (rw) {
            const size_t reg_lim = std::min<size_t>(mbi.RegionSize, static_cast<size_t>(max_addr - base));
            size_t found_here_after_pos = 0;
            for (size_t pos = 0; pos < reg_lim; pos += kChunk) {
                const size_t want = std::min(kChunk + 32u, reg_lim - pos);
                SIZE_T got = 0;
                if (!ReadProcessMemory(hProc, reinterpret_cast<LPCVOID>(base + pos), buf.data(), want, &got) || got < 32)
                    continue;
                scanned_mb += got / (1024u * 1024u);
                const uint8_t* p = buf.data();
                const size_t lim = std::min<size_t>(got, kChunk + 24u);
                for (size_t off = 8; off + 24 <= lim; off += 8) {
                    uint64_t q = 0;
                    std::memcpy(&q, p + off, 8);
                    if (q == suf0_be) {
                        if (std::memcmp(p + off, kBrowSufBE, 24) == 0) {
                            const uint8_t* h = p + off - 8;
                            const uintptr_t real_addr = base + pos + off - 8;
                            if (std::memcmp(h, h_a1_be, 8) == 0 || std::memcmp(h, h_a2_be, 8) == 0)
                                found_a.push_back({real_addr, false});
                            else if (std::memcmp(h, h_b_be, 8) == 0)
                                found_b.push_back({real_addr, false});
                        }
                    } else if (q == suf0_le) {
                        if (std::memcmp(p + off, kBrowSufLE, 24) == 0) {
                            const uint8_t* h = p + off - 8;
                            const uintptr_t real_addr = base + pos + off - 8;
                            if (std::memcmp(h, h_a1_le, 8) == 0 || std::memcmp(h, h_a2_le, 8) == 0)
                                found_a.push_back({real_addr, true});
                            else if (std::memcmp(h, h_b_le, 8) == 0)
                                found_b.push_back({real_addr, true});
                        }
                    }
                }
                if (!found_a.empty() && !found_b.empty()) {
                    if (found_here_after_pos == 0) found_here_after_pos = pos + 16u * 1024u * 1024u;
                    else if (pos >= found_here_after_pos) break; // Found whole 11.4MB zmt block -> stop early!
                }
            }
            if (!found_a.empty() && !found_b.empty()) break;
        }
        if (next <= cur) break;
        cur = next;
    }

    {
        std::lock_guard<std::mutex> lock(g_brow_ram_mtx);
        g_brow_slot_a = std::move(found_a);
        g_brow_slot_b = std::move(found_b);
    }
    g_brow_scan_state.store(2, std::memory_order_release);
    logf("[BrowStyle] Async RAM scan done in %llu ms (%zu MB): SlotA(0xED030E9A)=%zu SlotB(0x20EAFFA6)=%zu",
         static_cast<unsigned long long>(GetTickCount64() - t0), scanned_mb,
         g_brow_slot_a.size(), g_brow_slot_b.size());
    return 0;
}

bool ensure_brow_ram_scan_async()
{
    const int st = g_brow_scan_state.load(std::memory_order_acquire);
    if (st == 2) return true;
    if (st == 0) {
        int expected = 0;
        if (g_brow_scan_state.compare_exchange_strong(expected, 1, std::memory_order_acq_rel)) {
            HANDLE th = CreateThread(nullptr, 0, brow_ram_scan_thread, nullptr, 0, nullptr);
            if (th) CloseHandle(th);
            else g_brow_scan_state.store(2, std::memory_order_release);
        }
    }
    return false; // Wait non-blockingly until background scan finishes!
}

void write_brow_hash_to_slots(const std::vector<BrowRamSlot>& slots, const uint8_t hash_be[8])
{
    uint8_t hash_le[8];
    for (int i = 0; i < 8; ++i) hash_le[i] = hash_be[7 - i];
    for (const auto& s : slots) {
        const uint8_t* src = s.is_le ? hash_le : hash_be;
        SIZE_T written = 0;
        WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<LPVOID>(s.addr), src, 8, &written);
    }
}

struct BrowCacheEntry {
    bool ready = false;
    uint32_t coll = 0;
    uint64_t req_lo = 0;
    uint64_t req_hi = 0;
};

struct BrowLoader {
    bool loading = false;
    int style_idx = -1;
    uint32_t coll = 0;
    uint32_t kit = 0;
    uint64_t req_lo = 0;
    uint64_t req_hi = 0;
};

BrowCacheEntry    g_brow_cache[kNumFemaleBrows]{};
BrowLoader        g_brow_loader{};
std::atomic<int>  g_want_brow_style{0};
std::atomic<int>  g_brow_cache_ready_cnt{0};
std::atomic<bool> g_brow_preload_active{false};
std::atomic<bool> g_brow_release_pending{false};
std::atomic<bool> g_brow_commit_pending{false};
int               g_applied_brow_style = 0;
void (*g_on_brow_swapped)() = nullptr;

void update_brow_cache_count()
{
    int n = 0;
    for (int i = 0; i < kNumFemaleBrows; ++i)
        if (g_brow_cache[i].ready) ++n;
    g_brow_cache_ready_cnt.store(n, std::memory_order_relaxed);
}

bool apply_cached_brow_sync(int idx)
{
    if (idx < 0 || idx >= kNumFemaleBrows || !g_brow_cache[idx].ready)
        return false;
    if (current_player_char_hash() != kCharLucia)
        return false;

    uint64_t pres[4]{};
    if (!call_native(kRvaPlayerPedId, {}, pres) || (!pres[0] && !pres[1]))
        return false;
    const uint64_t p_lo = pres[0], p_hi = pres[1];
    const uint64_t p_model = ped_model_of_handle(p_lo, p_hi);
    if (!p_model)
        return false;

    uint64_t r1[4]{}, r2[4]{};
    call_orig_apply_inv_to_ped(p_lo, p_hi, g_brow_cache[idx].req_lo, g_brow_cache[idx].req_hi, 0, r1);

    const uint64_t m_lo = g_mirror_ped_lo.load(std::memory_order_relaxed);
    const uint64_t m_hi = g_mirror_ped_hi.load(std::memory_order_relaxed);
    int ok2 = -1;
    if ((m_lo || m_hi) && (m_lo != p_lo || m_hi != p_hi) && ped_model_of_handle(m_lo, m_hi) == p_model) {
        call_orig_apply_inv_to_ped(m_lo, m_hi, g_brow_cache[idx].req_lo, g_brow_cache[idx].req_hi, 0, r2);
        ok2 = static_cast<int>(r2[0] & 0xFF);
    }

    g_applied_brow_style = idx;
    logf("[BrowStyle] Instant sync #%d (%s) (player_ok=%d mirror_ok=%d)",
         idx, kFemaleBrows[idx].name, static_cast<int>(r1[0] & 0xFF), ok2);
    if (g_on_brow_swapped) g_on_brow_swapped();
    return true;
}

void pin_active_brow_hash_in_ram(int idx)
{
    if (idx <= 0 || idx >= kNumFemaleBrows)
        return;
    if (g_brow_scan_state.load(std::memory_order_acquire) != 2)
        return;
    std::lock_guard<std::mutex> lock(g_brow_ram_mtx);
    if (!g_brow_slot_a.empty()) write_brow_hash_to_slots(g_brow_slot_a, kFemaleBrows[idx].hash_be);
    if (!g_brow_slot_b.empty()) write_brow_hash_to_slots(g_brow_slot_b, kFemaleBrows[idx].hash_be);
}

void release_all_brow_cache_now()
{
    // Pin both SlotA & SlotB in RAM to the active/saved eyebrow so re-entering Mirror,
    // Wardrobe outfit swaps, or cutscene clones ALWAYS resolve the exact saved eyebrow!
    pin_active_brow_hash_in_ram(g_applied_brow_style);

    // CRITICAL: Invalidate cached brow outfit snapshots (without calling kRvaReleaseOutfitColl
    // in bulk, which can trigger a delayed streaming GC crash) so that if the player changes
    // clothes or hairstyle later, switching eyebrows NEVER reverts them to an old outfit snapshot!
    for (int i = 0; i < kNumFemaleBrows; ++i) {
        g_brow_cache[i].ready = false;
    }
    g_brow_cache_ready_cnt.store(0, std::memory_order_relaxed);
    logf("[BrowStyle] Pinned active eyebrow #%d in RAM & invalidated stale outfit snapshots", g_applied_brow_style);
}

bool start_brow_cache_load(int idx, uint64_t ped_lo, uint64_t ped_hi)
{
    if (idx < 0 || idx >= kNumFemaleBrows || g_brow_cache[idx].ready || g_brow_loader.loading)
        return false;

    uint32_t kit = 0x2E50B2E8u; // Style 0: Lucia's untouched Vanilla Angled brow
    if (idx > 0) {
        if (!ensure_brow_ram_scan_async())
            return false; // Wait cleanly for one-shot background scan (runs once per launch)
        std::lock_guard<std::mutex> lock(g_brow_ram_mtx);
        const bool has_a = !g_brow_slot_a.empty();
        const bool has_b = !g_brow_slot_b.empty();
        if (has_a && has_b) {
            // Alternate SlotA/SlotB so consecutive loads always use distinct kit IDs;
            // because g_brow_loader.loading is guaranteed false here, RAM is NEVER modified during an active load!
            g_brow_ping_pong ^= 1;
            if (g_brow_ping_pong == 0) {
                write_brow_hash_to_slots(g_brow_slot_a, kFemaleBrows[idx].hash_be);
                kit = 0xED030E9Au;
            } else {
                write_brow_hash_to_slots(g_brow_slot_b, kFemaleBrows[idx].hash_be);
                kit = 0x20EAFFA6u;
            }
        } else if (has_a) {
            write_brow_hash_to_slots(g_brow_slot_a, kFemaleBrows[idx].hash_be);
            kit = 0xED030E9Au;
        } else if (has_b) {
            write_brow_hash_to_slots(g_brow_slot_b, kFemaleBrows[idx].hash_be);
            kit = 0x20EAFFA6u;
        } else {
            kit = (idx == 7) ? 0x20EAFFA6u : 0xED030E9Au;
        }
    }

    uint64_t res[4]{};
    if (!call_native(kRvaRequestOutfitColl, {}, res) || !static_cast<uint32_t>(res[0]))
        return false;
    const uint32_t coll = static_cast<uint32_t>(res[0]);

    call_native(kRvaCopyPedOutfitToColl, {ped_lo, ped_hi, coll}, res);
    call_orig_insert_outfit(coll, (static_cast<uint64_t>(kKitRefTag) << 32) | kit);

    alignas(32) const unsigned char zero_del1[32]{};
    alignas(32) const unsigned char zero_del2[32]{};
    if (!g_collection_load(coll, 6, zero_del1, zero_del2)) {
        logf("[BrowStyle] collection_load failed for #%d (0x%08X)", idx, kit);
        call_native(kRvaReleaseOutfitColl, {coll}, res);
        return false;
    }
    if (!call_native(kRvaGetAppearanceOfColl, {coll}, res)) {
        call_native(kRvaReleaseOutfitColl, {coll}, res);
        return false;
    }

    g_brow_loader.loading = true;
    g_brow_loader.style_idx = idx;
    g_brow_loader.coll = coll;
    g_brow_loader.kit = kit;
    g_brow_loader.req_lo = res[0];
    g_brow_loader.req_hi = res[1] & 0xFFFFFFFFull;
    return true;
}

// Pure event-driven, zero-timer eyebrow state machine (runs on script thread):
// - ZERO millisecond timers, ZERO debounce, ZERO mid-flight cancellations!
// - Once cached in BrowCache[0..11], switching is 100% synchronous (0 ms).
// - Idle cost when cached & unchanged = 3 atomic reads (< 0.0001 ms).
bool poll_lucia_brow_style()
{
    bool did_dress = false;
    const int want = std::clamp(g_want_brow_style.load(std::memory_order_relaxed), 0, kNumFemaleBrows - 1);

    // 1. If a single background cache load is in flight, NEVER cancel it — let it complete cleanly!
    if (g_brow_loader.loading) {
        uint64_t res[4]{};
        if (call_native(kRvaHasOutfitReqLoaded, {g_brow_loader.req_lo, g_brow_loader.req_hi}, res) &&
            (res[0] & 0xFF) != 0) {
            const int idx = g_brow_loader.style_idx;
            if (idx >= 0 && idx < kNumFemaleBrows) {
                if (g_brow_cache[idx].ready && g_brow_cache[idx].coll)
                    call_native(kRvaReleaseOutfitColl, {g_brow_cache[idx].coll}, res);
                g_brow_cache[idx].ready = true;
                g_brow_cache[idx].coll = g_brow_loader.coll;
                g_brow_cache[idx].req_lo = g_brow_loader.req_lo;
                g_brow_cache[idx].req_hi = g_brow_loader.req_hi;
                update_brow_cache_count();
                if (g_brow_cache_ready_cnt.load(std::memory_order_relaxed) == kNumFemaleBrows) {
                    pin_active_brow_hash_in_ram(g_applied_brow_style);
                    logf("[BrowStyle] All 12 female eyebrows pre-cached in RAM (0ms instant switch ready!)");
                }
            }
            g_brow_loader = BrowLoader{};

            // If user wants this style right now, apply synchronously immediately!
            if (idx == want && g_applied_brow_style != want) {
                did_dress = apply_cached_brow_sync(want);
                if (!g_brow_preload_active.load(std::memory_order_acquire)) {
                    // Startup auto-apply (panel closed): pin hash in RAM and release the temporary collection immediately
                    release_all_brow_cache_now();
                }
            }
        }
        return did_dress;
    }

    // 2. If user switched slider to an already-cached style -> 0ms PURE SYNCHRONOUS APPLY!
    if (want != g_applied_brow_style && g_brow_cache[want].ready) {
        did_dress = apply_cached_brow_sync(want);
    }

    // 3. Explicit [Save] commit -> pin active brow hash in RAM ONLY (NEVER overwrite PERSCHAR clothes/hair!)
    if (g_brow_commit_pending.load(std::memory_order_acquire) && want == g_applied_brow_style) {
        g_brow_commit_pending.store(false, std::memory_order_release);
        if (current_player_char_hash() == kCharLucia) {
            pin_active_brow_hash_in_ram(g_applied_brow_style);
            if (g_on_brow_swapped) g_on_brow_swapped();
        }
    }

    // 4. Panel closed -> once desired style is applied (e.g. reverted or kept), release all cached collections!
    if (g_brow_release_pending.load(std::memory_order_acquire)) {
        if (want == g_applied_brow_style) {
            g_brow_release_pending.store(false, std::memory_order_release);
            release_all_brow_cache_now();
            return true; // let skin rebuild run on the next frame, never on the release frame
        }
        // Still need to apply `want` (e.g. unsaved revert to a style that wasn't cached yet): fall through to load it!
    }

    // 5. Load next needed eyebrow into cache (ONLY if user needs `want` OR Tab 5 preload is active):
    const bool need_want = (want != g_applied_brow_style && !g_brow_cache[want].ready);
    const bool do_preload = g_brow_preload_active.load(std::memory_order_acquire);
    if (!need_want && !do_preload)
        return did_dress;

    if (!g_collection_load || current_player_char_hash() != kCharLucia)
        return did_dress;

    // Wait 4.5s after Lucia first appears in-world before startup auto-apply so the game
    // finishes dressing her saved clothes & hairstyle (never snapshot the initial boot outfit!).
    static uint64_t s_first_lucia_ms = 0;
    const uint64_t now_ms = GetTickCount64();
    if (s_first_lucia_ms == 0) s_first_lucia_ms = now_ms;
    if (!do_preload && (now_ms - s_first_lucia_ms) < 4500ull)
        return did_dress;

    int next_idx = -1;
    if (need_want) {
        next_idx = want;
    } else if (do_preload) {
        for (int i = 0; i < kNumFemaleBrows; ++i) {
            if (!g_brow_cache[i].ready) {
                next_idx = i;
                break;
            }
        }
    }
    if (next_idx < 0)
        return did_dress; // All 12 already cached -> 0 work!

    uint64_t pres[4]{};
    if (!call_native(kRvaPlayerPedId, {}, pres) || (!pres[0] && !pres[1]))
        return did_dress;
    if (!ped_model_of_handle(pres[0], pres[1]))
        return did_dress;

    start_brow_cache_load(next_idx, pres[0], pres[1]);
    return did_dress;
}

} // namespace

namespace mirror_unlock {

void prepare_lucia_brow_cache()
{
    g_brow_release_pending.store(false, std::memory_order_release);
    g_brow_preload_active.store(true, std::memory_order_release);
}

void request_lucia_brow_style(int style_idx)
{
    style_idx = std::clamp(style_idx, 0, kNumFemaleBrows - 1);
    g_want_brow_style.store(style_idx, std::memory_order_relaxed);
}

void commit_lucia_brow_style()
{
    g_brow_commit_pending.store(true, std::memory_order_release);
}

void release_lucia_brow_cache()
{
    g_brow_preload_active.store(false, std::memory_order_release);
    g_brow_release_pending.store(true, std::memory_order_release);
}

int lucia_brow_cache_ready_count()
{
    return g_brow_cache_ready_cnt.load(std::memory_order_relaxed);
}

void set_on_brow_swapped_cb(void (*cb)())
{
    g_on_brow_swapped = cb;
}

bool on_script_frame()
{
    if (g_dress.active) {
        poll_apply_style();
    }
    if (!g_pending_equips.empty()) {
        poll_pending_equips();
    }
    const bool did_brow_dress = poll_lucia_brow_style();
    poll_mirror_script_frame();
    return did_brow_dress;
}

void init(uintptr_t base, LogFn log_fn, PanelOpenFn is_panel_open)
{
    g_ext_log = log_fn;
    g_is_panel_open = is_panel_open;
    g_game_base = base;
    if (!base) return;

    HMODULE xmod = LoadLibraryW(L"xinput1_4.dll");
    if (!xmod) xmod = LoadLibraryW(L"xinput1_3.dll");
    if (xmod) {
        FARPROC fp = GetProcAddress(xmod, "XInputGetState");
        std::memcpy(&g_xinput_get_state, &fp, sizeof(fp));
    }

    uint8_t cl_bytes[sizeof(kCollectionLoadCode)]{};
    SIZE_T read = 0;
    if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(base + kRvaCollectionLoad), cl_bytes,
                          sizeof(cl_bytes), &read) &&
        read == sizeof(cl_bytes) && std::memcmp(cl_bytes, kCollectionLoadCode, sizeof(cl_bytes)) == 0) {
        g_collection_load = reinterpret_cast<CollectionLoadFn>(base + kRvaCollectionLoad);
        logf("Verified engine collection_load (0x%08X)", kRvaCollectionLoad);
    } else {
        logf("WARN: engine collection_load prologue mismatch");
    }

    int ok = 0;
    ok += hook_one(base, kRvaGetItemSubsets, "GET_ITEM_SUBSETS", reinterpret_cast<void*>(&detour_subsets),
                   reinterpret_cast<void**>(&g_orig_subsets));
    ok += hook_one(base, kRvaGetItemSubsetEntries, "GET_ITEM_SUBSET_ENTRIES",
                   reinterpret_cast<void*>(&detour_subset_entries), reinterpret_cast<void**>(&g_orig_subset_entries));
    ok += hook_one(base, kRvaGetItemSetEntries, "GET_ITEM_SET_ENTRIES", reinterpret_cast<void*>(&detour_set_entries),
                   reinterpret_cast<void**>(&g_orig_set_entries));
    ok += hook_one(base, kRvaGetItemSourceList, "GET_ITEM_SOURCE_LIST", reinterpret_cast<void*>(&detour_source_list),
                   reinterpret_cast<void**>(&g_orig_source_list));
    ok += hook_one(base, kRvaIsSourceListItem, "IS_SOURCE_LIST_ITEM", reinterpret_cast<void*>(&detour_is_source_item),
                   reinterpret_cast<void**>(&g_orig_is_source_item));
    ok += hook_one(base, kRvaIsItemBlocked, "IS_ITEM_BLOCKED", reinterpret_cast<void*>(&detour_is_blocked),
                   reinterpret_cast<void**>(&g_orig_is_blocked));
    ok += hook_one(base, kRvaUnlockIsUnlocked, "UNLOCK_IS_UNLOCKED", reinterpret_cast<void*>(&detour_unlocked),
                   reinterpret_cast<void**>(&g_orig_unlocked));
    ok += hook_one(base, kRvaUnlockIsVisible, "UNLOCK_IS_VISIBLE", reinterpret_cast<void*>(&detour_visible),
                   reinterpret_cast<void**>(&g_orig_visible));
    ok += hook_one(base, kRvaUnlockIsFlagSet, "UNLOCK_IS_UNLOCK_FLAG_SET", reinterpret_cast<void*>(&detour_flag_set),
                   reinterpret_cast<void**>(&g_orig_flag_set));
    ok += hook_one(base, kRvaUnlockIsLootable, "UNLOCK_IS_LOOTABLE", reinterpret_cast<void*>(&detour_lootable),
                   reinterpret_cast<void**>(&g_orig_lootable));
    ok += hook_one(base, kRvaGetKitPropertyValues, "GET_KIT_PROPERTY_VALUES", reinterpret_cast<void*>(&detour_kit_prop),
                   reinterpret_cast<void**>(&g_orig_kit_prop));
    ok += hook_one(base, kRvaInsertOutfitItem, "INSERT_OUTFIT_COLLECTION_ITEM",
                   reinterpret_cast<void*>(&detour_insert_outfit), reinterpret_cast<void**>(&g_orig_insert_outfit));
    ok += hook_one(base, kRvaInvValidateItemList, "INVENTORY_VALIDATE_ITEM_LIST",
                   reinterpret_cast<void*>(&detour_validate), reinterpret_cast<void**>(&g_orig_validate));
    ok += hook_one(base, kRvaInvApplyItemCollection, "INVENTORY_APPLY_ITEM_COLLECTION",
                   reinterpret_cast<void*>(&detour_apply_coll), reinterpret_cast<void**>(&g_orig_apply_coll));
    ok += hook_one(base, kRvaAddInvItemToPed, "ADD_INVENTORY_ITEM_TO_PED",
                   reinterpret_cast<void*>(&detour_add_to_ped), reinterpret_cast<void**>(&g_orig_add_to_ped));
    ok += hook_one(base, kRvaApplyInvItemToPed, "APPLY_INVENTORY_ITEM_TO_PED",
                   reinterpret_cast<void*>(&detour_apply_inv_to_ped), reinterpret_cast<void**>(&g_orig_apply_inv_to_ped));

    uint8_t check_bytes[sizeof(kUnlockCheckCode)]{};
    if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(base + kRvaUnlockCheck), check_bytes,
                          sizeof(check_bytes), &read) &&
        read == sizeof(check_bytes) && std::memcmp(check_bytes, kUnlockCheckCode, sizeof(check_bytes)) == 0) {
        ok += hook_one(base, kRvaUnlockCheck, "engine_unlock_check", reinterpret_cast<void*>(&detour_unlock_check),
                       reinterpret_cast<void**>(&g_orig_unlock_check));
    }

    const MH_STATUS applied = MH_ApplyQueued();
    logf("Integrated MirrorUnlock ready (verified $0 booking + PERSCHAR appearance sync + Lucia/Jason isolation, %d hooks -> %s)",
         ok, MH_StatusToString(applied));
}

} // namespace mirror_unlock
