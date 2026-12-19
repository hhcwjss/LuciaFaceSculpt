// MirrorUnlock.dll v12 - Minimal standalone VODKA mod (no VISE required)
// - Unlocks all story-mode Barber hairstyles, hair colors, and makeup in the safehouse bathroom mirror.
// - Books + equips selected items in inventory AND applies makeup directly to ped + PERSCHAR stored outfit.
// - Plays a crisp UI confirmation sound cue when makeup finishes applying.
// - Requires horizontal browse input (Left/Right/LB/RB) inside Makeup before A applies, making main-menu misfire impossible.
// - Blocks the Mirror script's APPLY_INVENTORY_ITEM_TO_PED revert when returning from Makeup to Mirror main menu.
// Target: GTA VI Xbox Series build 1.0.2.1 (SizeOfImage = 184995840, TimeDateStamp = 0x6AF783D4)

#include "mirror_unlock.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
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
#include <unordered_set>
#include <vector>

namespace {

// ---- Constants (GTA VI 1.0.2.1) ----------------------------------------------------------------

constexpr uint32_t kTargetImageSize = 184995840u;
constexpr uint32_t kTargetTimestamp = 0x6AF783D4u;

constexpr uint32_t kBarberJason = 0x50D3744Eu;
constexpr uint32_t kBarberLucia = 0x1546FB62u;
constexpr uint32_t kMirrorJason = 0xE993EC0Du;
constexpr uint32_t kMirrorLucia = 0xF5244559u;

constexpr uint32_t kInvLucia = 0xC0000002u;
constexpr uint32_t kInvJason = 0xC0000003u;

constexpr uint32_t kKitRefTag   = 0x44E21C90u;
constexpr uint32_t kBookReason  = 0xE4DF46D5u;
constexpr uint32_t kEquipReason = 0xC2BB4AFAu;
constexpr uint32_t kAnySlot     = 0xA1212100u;

constexpr uint32_t kRootLucia = 0x08C06145u;
constexpr uint32_t kRootJason = 0x24D62CE7u;

// Makeup nodes in Lucia's Barber tree (0x1546FB62)
constexpr bool is_makeup_node(uint32_t node)
{
    return node == 0x114C7BD5u || node == 0x77101E3Fu || node == 0x6EA386E6u || node == 0x847F5FEBu;
}

// Hooked native RVAs (1.0.2.1)
constexpr uint32_t kRvaGetFrameCount          = 0x03E85700u;
constexpr uint32_t kRvaGetItemSetEntries      = 0x03E8DA00u;
constexpr uint32_t kRvaGetItemSubsets         = 0x03E8DD30u;
constexpr uint32_t kRvaGetItemSubsetEntries   = 0x03E8DCC0u;
constexpr uint32_t kRvaGetItemSourceList      = 0x03E8DC00u;
constexpr uint32_t kRvaIsSourceListItem       = 0x03E8E090u;
constexpr uint32_t kRvaIsItemBlocked          = 0x03E8DFD0u;
constexpr uint32_t kRvaUnlockIsUnlocked       = 0x044CB870u;
constexpr uint32_t kRvaUnlockIsVisible        = 0x044CB930u;
constexpr uint32_t kRvaUnlockIsFlagSet        = 0x044CB810u;
constexpr uint32_t kRvaUnlockIsLootable       = 0x044CB750u;
constexpr uint32_t kRvaInsertOutfitItem       = 0x03E82810u;
constexpr uint32_t kRvaInvValidateItemList    = 0x03E8B970u;
constexpr uint32_t kRvaInvApplyItemCollection = 0x03E896A0u;
constexpr uint32_t kRvaGetAcquireCostsCount   = 0x03E8D040u;
constexpr uint32_t kRvaGetItemShopCost        = 0x03E8DA70u;
constexpr uint32_t kRvaFilloutBuyAwardCosts   = 0x03E8CCD0u;

// Direct-called native RVAs (invoked on script thread)
constexpr uint32_t kRvaGetItemPathset         = 0x03E8D6A0u;
constexpr uint32_t kRvaGetAllItemsForSlot     = 0x03E849D0u;
constexpr uint32_t kRvaInvAddItemByGuid       = 0x03E89270u;
constexpr uint32_t kRvaInvGetGuidFromItemId   = 0x03E8A200u;
constexpr uint32_t kRvaInvGetItemQty          = 0x03E8A820u;
constexpr uint32_t kRvaInvEquipItemWithGuid   = 0x03E89DC0u;

// Ped dressing + PERSCHAR outfit RVAs (1.0.2.1)
constexpr uint32_t kRvaPlayerPedId            = 0x04504480u;
constexpr uint32_t kRvaPlayerIndex            = 0x04501320u;
constexpr uint32_t kRvaPlayerCharHash         = 0x04500A90u;
constexpr uint32_t kRvaActivePerscharOutfit   = 0x03E848E0u;
constexpr uint32_t kRvaCopyCollToPerschar     = 0x03E83650u;
constexpr uint32_t kRvaRequestOutfitColl      = 0x03E8F4A0u;
constexpr uint32_t kRvaCopyPedOutfitToColl    = 0x03E83710u;
constexpr uint32_t kRvaGetAppearanceOfColl    = 0x03E84BB0u;
constexpr uint32_t kRvaHasOutfitReqLoaded     = 0x03E89020u;
constexpr uint32_t kRvaApplyInvItemToPed      = 0x03E82A30u;
constexpr uint32_t kRvaReleaseOutfitColl      = 0x03E8EE50u;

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

struct PendingDress {
    bool active = false;
    bool play_sound = false;
    uint32_t coll = 0;
    uint32_t kit = 0;
    uint64_t ped_lo = 0;
    uint64_t ped_hi = 0;
    uint64_t req_lo = 0;
    uint64_t req_hi = 0;
    uint64_t deadline_ms = 0;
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

// ---- Logging & Integration Callbacks -----------------------------------------------------------

mirror_unlock::LogFn g_ext_log = nullptr;
mirror_unlock::PanelOpenFn g_is_panel_open = nullptr;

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

// ---- Global State ------------------------------------------------------------------------------

uintptr_t g_game_base = 0;
CollectionLoadFn g_collection_load = nullptr;

std::atomic<uint64_t> g_last_mirror_ms{0};
std::atomic<uint32_t> g_last_mirror_shop{kMirrorLucia};
std::atomic<uint32_t> g_last_preview_item{0};
std::atomic<uint64_t> g_last_preview_ms{0};
std::atomic<uint64_t> g_last_preview_changed_ms{0};
std::atomic<uint64_t> g_last_apply_ms{0};
std::atomic<uint64_t> g_add_record_type{0};

std::atomic<uint32_t> g_pending_equip_item{0};
std::atomic<uint32_t> g_pending_equip_inv{0};
std::atomic<uint64_t> g_pending_equip_deadline_ms{0};
std::atomic<uint64_t> g_last_equip_try_ms{0};

std::atomic<uint64_t> g_manual_makeup_press_ms{0};
std::atomic<uint32_t> g_manual_makeup_item{0};
std::atomic<bool> g_makeup_browsed{false};
std::atomic<uint64_t> g_last_browse_ms{0};
std::atomic<uint32_t> g_applied_makeup_kit{0};
std::atomic<uint64_t> g_block_revert_until_ms{0};
PendingDress g_dress; // script thread only

std::mutex g_items_mutex;
std::unordered_set<uint32_t> g_mirror_items;
std::unordered_set<uint32_t> g_makeup_items;

NativeHandler g_orig_frame_count = nullptr;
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
NativeHandler g_orig_insert_outfit = nullptr;
NativeHandler g_orig_validate = nullptr;
NativeHandler g_orig_apply_coll = nullptr;
NativeHandler g_orig_apply_to_ped = nullptr;
NativeHandler g_orig_cost_count = nullptr;
NativeHandler g_orig_shop_cost = nullptr;
NativeHandler g_orig_buy_award_costs = nullptr;

using UnlockCheckFn = bool (*)(uint32_t id, const uint8_t* flag, void* transaction);
UnlockCheckFn g_orig_unlock_check = nullptr;

constexpr bool is_mirror_shop(uint32_t t) { return t == kMirrorLucia || t == kMirrorJason; }
constexpr uint32_t mirror_to_barber(uint32_t t)
{
    if (t == kMirrorLucia) return kBarberLucia;
    if (t == kMirrorJason) return kBarberJason;
    return t;
}

void touch_mirror(uint32_t shop)
{
    g_last_mirror_ms.store(GetTickCount64(), std::memory_order_relaxed);
    if (is_mirror_shop(shop))
        g_last_mirror_shop.store(shop, std::memory_order_relaxed);
}

bool mirror_active()
{
    const uint64_t last = g_last_mirror_ms.load(std::memory_order_relaxed);
    return last != 0 && (GetTickCount64() - last) < 20000ull;
}

bool is_mirror_item(uint32_t item)
{
    if (!item) return false;
    std::lock_guard<std::mutex> lock(g_items_mutex);
    return g_mirror_items.count(item) != 0;
}

bool is_makeup_item(uint32_t item)
{
    if (!item) return false;
    std::lock_guard<std::mutex> lock(g_items_mutex);
    return g_makeup_items.count(item) != 0;
}

inline uint32_t arg_u32(const NativeCallContext* c, int i)
{
    return static_cast<uint32_t>(c->args[i]);
}

// ---- Direct Native Invokers (script thread only) -----------------------------------------------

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

// ---- Dress Ped + Update PERSCHAR Stored Outfit with Makeup Kit ---------------------------------

void start_dress_makeup(uint32_t makeup_kit, bool play_sound)
{
    if (!makeup_kit || !g_collection_load) {
        logf("start_dress_makeup(0x%08X): collection_load missing", makeup_kit);
        return;
    }
    // Release any previous unfinished collection
    if (g_dress.active && g_dress.coll) {
        uint64_t tmp[4];
        call_native(kRvaReleaseOutfitColl, {g_dress.coll}, tmp);
        g_dress = PendingDress{};
    }

    uint64_t res[4];
    if (!call_native(kRvaPlayerPedId, {}, res) || (!res[0] && !res[1])) {
        logf("start_dress_makeup: PLAYER_PED_ID failed");
        return;
    }
    const uint64_t ped_lo = res[0], ped_hi = res[1];

    if (!call_native(kRvaRequestOutfitColl, {}, res) || !static_cast<uint32_t>(res[0])) {
        logf("start_dress_makeup: REQUEST_OUTFIT_COLLECTION failed");
        return;
    }
    const uint32_t coll = static_cast<uint32_t>(res[0]);

    // Copy current ped outfit (clothes + hair + accessories) into collection, then insert makeup kit
    call_native(kRvaCopyPedOutfitToColl, {ped_lo, ped_hi, coll}, res);
    call_orig_insert_outfit(coll, (static_cast<uint64_t>(kKitRefTag) << 32) | makeup_kit);

    // Update PERSCHAR stored outfit so exiting the mirror keeps the makeup!
    if (call_native(kRvaPlayerIndex, {}, res)) {
        const uint64_t player = res[0];
        if (call_native(kRvaPlayerCharHash, {player}, res)) {
            const uint32_t who = static_cast<uint32_t>(res[0]);
            if (who && call_native(kRvaActivePerscharOutfit, {who, 0}, res)) {
                const uint32_t active_outfit = static_cast<uint32_t>(res[0]);
                if (active_outfit) {
                    call_native(kRvaCopyCollToPerschar, {who, coll, active_outfit}, res);
                    if (play_sound) {
                        logf("Updated PERSCHAR outfit (who=0x%08X outfit=0x%08X) with makeup 0x%08X",
                             who, active_outfit, makeup_kit);
                    }
                }
            }
        }
    }

    alignas(32) const unsigned char zero_del1[32]{};
    alignas(32) const unsigned char zero_del2[32]{};
    const bool loaded = g_collection_load(coll, 6, zero_del1, zero_del2);
    if (!loaded) {
        logf("start_dress_makeup: collection_load returned false for 0x%08X", makeup_kit);
        call_native(kRvaReleaseOutfitColl, {coll}, res);
        return;
    }

    if (!call_native(kRvaGetAppearanceOfColl, {coll}, res)) {
        call_native(kRvaReleaseOutfitColl, {coll}, res);
        return;
    }
    g_dress.active = true;
    g_dress.play_sound = play_sound;
    g_dress.coll = coll;
    g_dress.kit = makeup_kit;
    g_dress.ped_lo = ped_lo;
    g_dress.ped_hi = ped_hi;
    g_dress.req_lo = res[0];
    g_dress.req_hi = res[1] & 0xFFFFFFFFull;
    g_dress.deadline_ms = GetTickCount64() + 5000ull;
    if (play_sound)
        logf("Started dressing ped with makeup 0x%08X (coll=0x%08X)", makeup_kit, coll);
}

void poll_dress_makeup()
{
    if (!g_dress.active)
        return;
    uint64_t res[4];
    if (call_native(kRvaHasOutfitReqLoaded, {g_dress.req_lo, g_dress.req_hi}, res) && (res[0] & 0xFF) != 0) {
        if (g_orig_apply_to_ped) {
            uint64_t a[5] = {g_dress.ped_lo, g_dress.ped_hi, g_dress.req_lo, g_dress.req_hi, 0};
            NativeCallContext ctx{a, res, 5, 0};
            g_orig_apply_to_ped(&ctx);
        } else {
            call_native(kRvaApplyInvItemToPed, {g_dress.ped_lo, g_dress.ped_hi, g_dress.req_lo, g_dress.req_hi, 0}, res);
        }
        call_native(kRvaReleaseOutfitColl, {g_dress.coll}, res);
        if (g_dress.play_sound) {
            logf("DRESSED PED SUCCESS with makeup 0x%08X! (playing confirm sound)", g_dress.kit);
            play_confirm_sound();
        }
        g_dress = PendingDress{};
        return;
    }
    if (GetTickCount64() > g_dress.deadline_ms) {
        call_native(kRvaReleaseOutfitColl, {g_dress.coll}, res);
        logf("dress_makeup timed out for 0x%08X", g_dress.kit);
        g_dress = PendingDress{};
    }
}

// ---- Inventory Book + Equip --------------------------------------------------------------------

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

bool inv_equip_item(uint32_t inv, uint32_t item, int64_t& out_req)
{
    out_req = -1;
    uint64_t guid[2]{};
    if (!inv_get_guid(inv, item, guid))
        return false;
    uint64_t res[4];
    if (!call_native(kRvaInvEquipItemWithGuid, {inv, reinterpret_cast<uint64_t>(&guid[0]), 1, kEquipReason}, res))
        return false;
    out_req = static_cast<int64_t>(static_cast<int32_t>(res[0]));
    return true;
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

bool inv_book_item(uint32_t inv, uint32_t item, int64_t& out_req)
{
    out_req = -1;
    const uint64_t rec_type = g_add_record_type.load(std::memory_order_relaxed);
    if (!rec_type) {
        logf("book_item(0x%08X): add_record_type not learned yet!", item);
        return false;
    }
    BookPlace place{};
    const bool has_place = inv_find_place(inv, item, place);
    uint32_t pathset = 0xFFFFFFFFu;
    if (!has_place) {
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
    if (has_place) {
        std::memcpy(record + 0x2C, place.parent, 16);
        std::memcpy(record + 0x3C, &place.slot, 4);
    }
    std::memcpy(record + 0x40, &pathset, 4);

    uint64_t res[4];
    if (!call_native(kRvaInvAddItemByGuid, {inv, reinterpret_cast<uint64_t>(record)}, res))
        return false;
    out_req = static_cast<int64_t>(res[0]);
    logf("BOOKED item 0x%08X into inv 0x%08X (slot=0x%08X) -> req=%lld",
         item, inv, place.slot, static_cast<long long>(out_req));
    return true;
}

void book_and_equip_now(uint32_t item, const char* trigger, bool also_dress)
{
    if (!item) return;
    const uint32_t inv = (g_last_mirror_shop.load(std::memory_order_relaxed) == kMirrorJason) ? kInvJason : kInvLucia;
    const uint32_t qty = inv_item_qty(inv, item);
    logf("[%s] APPLY item 0x%08X (inv=0x%08X, owned_qty=%u)", trigger, item, inv, qty);

    if (qty == 0) {
        int64_t book_req = -1;
        inv_book_item(inv, item, book_req);
    }
    int64_t eq_req = -1;
    if (inv_equip_item(inv, item, eq_req)) {
        logf("[%s] EQUIPPED item 0x%08X immediately -> req=%lld", trigger, item, static_cast<long long>(eq_req));
    } else {
        const uint64_t now = GetTickCount64();
        g_pending_equip_inv.store(inv, std::memory_order_relaxed);
        g_pending_equip_deadline_ms.store(now + 4000ull, std::memory_order_relaxed);
        g_last_equip_try_ms.store(now, std::memory_order_relaxed);
        g_pending_equip_item.store(item, std::memory_order_relaxed);
    }
    if (also_dress) {
        g_applied_makeup_kit.store(item, std::memory_order_relaxed);
        start_dress_makeup(item, true);
    }
}

void try_pending_work_on_script_thread()
{
    poll_dress_makeup();

    const uint64_t now = GetTickCount64();

    // 1. Makeup-only A/Enter press handler (waits 80ms so native APPLY runs first if it wants to)
    uint64_t press_ms = g_manual_makeup_press_ms.load(std::memory_order_relaxed);
    if (press_ms != 0 && now >= press_ms + 80ull) {
        if (g_manual_makeup_press_ms.compare_exchange_strong(press_ms, 0ull, std::memory_order_relaxed)) {
            const uint32_t pressed_item = g_manual_makeup_item.exchange(0, std::memory_order_relaxed);
            const uint32_t current_item = g_last_preview_item.load(std::memory_order_relaxed);
            if (g_makeup_browsed.load(std::memory_order_relaxed) &&
                pressed_item && pressed_item == current_item && is_makeup_item(current_item) &&
                (now - g_last_apply_ms.load(std::memory_order_relaxed)) > 350ull) {
                g_last_apply_ms.store(now, std::memory_order_relaxed);
                book_and_equip_now(current_item, "MAKEUP_APPLY", true);
            }
        }
    }

    // 2. Time-based pending equip retry
    const uint32_t item = g_pending_equip_item.load(std::memory_order_relaxed);
    if (!item) return;
    const uint64_t last_try = g_last_equip_try_ms.load(std::memory_order_relaxed);
    if (now < last_try + 50ull)
        return;
    g_last_equip_try_ms.store(now, std::memory_order_relaxed);

    if (now > g_pending_equip_deadline_ms.load(std::memory_order_relaxed)) {
        g_pending_equip_item.store(0, std::memory_order_relaxed);
        return;
    }
    const uint32_t inv = g_pending_equip_inv.load(std::memory_order_relaxed);
    int64_t req = -1;
    if (inv_equip_item(inv, item, req)) {
        g_pending_equip_item.store(0, std::memory_order_relaxed);
        logf("PENDING EQUIP SUCCESS for 0x%08X -> req=%lld", item, static_cast<long long>(req));
    }
}

void learn_add_record_type(uint64_t list)
{
    if (g_add_record_type.load(std::memory_order_relaxed) != 0)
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
        if (reason != kBookReason || count == 0 || count > 1000 || type < 0x10000)
            continue;
        g_add_record_type.store(type, std::memory_order_relaxed);
        logf("Learned add_record_type=0x%016llX", static_cast<unsigned long long>(type));
        return;
    }
}

// Background input watcher: ONLY for Makeup items in the mirror
using XInputGetStateFn = DWORD (WINAPI*)(DWORD, XINPUT_STATE*);

DWORD WINAPI makeup_input_thread(LPVOID)
{
    HMODULE xmod = LoadLibraryW(L"xinput1_4.dll");
    if (!xmod) xmod = LoadLibraryW(L"xinput1_3.dll");
    XInputGetStateFn pXInputGetState = nullptr;
    if (xmod) {
        FARPROC fp = GetProcAddress(xmod, "XInputGetState");
        std::memcpy(&pXInputGetState, &fp, sizeof(fp));
    }

    bool prev_a = false;
    bool prev_b = false;
    for (;;) {
        Sleep(25);
        if (g_is_panel_open && g_is_panel_open()) {
            prev_a = false;
            prev_b = false;
            continue;
        }
        if (!mirror_active()) {
            prev_a = false;
            prev_b = false;
            g_makeup_browsed.store(false, std::memory_order_relaxed);
            g_applied_makeup_kit.store(0, std::memory_order_relaxed);
            g_last_preview_item.store(0, std::memory_order_relaxed);
            continue;
        }
        const uint64_t now = GetTickCount64();
        bool a_down = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
        bool b_down = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 || (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
        bool browse_down = (GetAsyncKeyState(VK_LEFT) & 0x8000) != 0 || (GetAsyncKeyState(VK_RIGHT) & 0x8000) != 0 ||
                           (GetAsyncKeyState('A') & 0x8000) != 0 || (GetAsyncKeyState('D') & 0x8000) != 0 ||
                           (GetAsyncKeyState('Q') & 0x8000) != 0 || (GetAsyncKeyState('E') & 0x8000) != 0;
        if (pXInputGetState) {
            XINPUT_STATE st{};
            if (pXInputGetState(0, &st) == ERROR_SUCCESS) {
                const WORD w = st.Gamepad.wButtons;
                if (w & XINPUT_GAMEPAD_A) a_down = true;
                if (w & XINPUT_GAMEPAD_B) b_down = true;
                if ((w & (XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT |
                          XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER)) ||
                    st.Gamepad.sThumbLX < -12000 || st.Gamepad.sThumbLX > 12000) {
                    browse_down = true;
                }
            }
        }

        if (browse_down)
            g_last_browse_ms.store(now, std::memory_order_relaxed);

        // Pressing B/ESC returns from Makeup to Mirror main menu -> disarm browse & block mirror's old-makeup revert
        if (b_down && !prev_b) {
            const bool was_browsed = g_makeup_browsed.exchange(false, std::memory_order_relaxed);
            g_manual_makeup_press_ms.store(0, std::memory_order_relaxed);
            g_manual_makeup_item.store(0, std::memory_order_relaxed);
            g_last_preview_item.store(0, std::memory_order_relaxed);
            if (was_browsed && g_applied_makeup_kit.load(std::memory_order_relaxed) != 0) {
                g_block_revert_until_ms.store(now + 1500ull, std::memory_order_relaxed);
            }
        }

        const uint32_t item = g_last_preview_item.load(std::memory_order_relaxed);
        const bool can_apply = g_makeup_browsed.load(std::memory_order_relaxed) &&
                               item && is_makeup_item(item) &&
                               (now - g_last_preview_changed_ms.load(std::memory_order_relaxed)) >= 200ull &&
                               (now - g_last_preview_ms.load(std::memory_order_relaxed)) <= 10000ull;

        if (can_apply && a_down && !prev_a) {
            g_manual_makeup_item.store(item, std::memory_order_relaxed);
            g_manual_makeup_press_ms.store(now, std::memory_order_relaxed);
        }
        prev_a = a_down;
        prev_b = b_down;
    }
    return 0;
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
    }
    orig(c);
    if (swapped_idx >= 0)
        c->args[swapped_idx] = saved_val;
}

void detour_frame_count(NativeCallContext* c)
{
    g_orig_frame_count(c);
    if (g_dress.active || g_pending_equip_item.load(std::memory_order_relaxed) != 0 ||
        g_manual_makeup_press_ms.load(std::memory_order_relaxed) != 0) {
        try_pending_work_on_script_thread();
    }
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
    const uint32_t node = arg_u32(c, 1);
    if (is_mirror_shop(static_cast<uint32_t>(orig_type))) {
        touch_mirror(static_cast<uint32_t>(orig_type));
        const bool mk = is_makeup_node(node);
        c->args[0] = mirror_to_barber(static_cast<uint32_t>(orig_type));
        g_orig_set_entries(c);
        c->args[0] = orig_type;
        if (c->result) {
            const auto* span = reinterpret_cast<const SetEntrySpan*>(c->result);
            if (span->entries && span->count > 0 && span->count < 10000 && span->stride == sizeof(SetEntry)) {
                std::lock_guard<std::mutex> lock(g_items_mutex);
                for (uint32_t i = 0; i < span->count; ++i) {
                    g_mirror_items.insert(span->entries[i].item);
                    if (mk)
                        g_makeup_items.insert(span->entries[i].item);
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
    if (c->arg_count >= 1 && c->result && mirror_active())
        c->result[0] = 0;
}

void force_unlock_in_mirror(NativeCallContext* c)
{
    if (c->arg_count >= 1 && c->args && c->result && (c->result[0] & 0xFF) == 0 && mirror_active())
        c->result[0] = 1;
}

void detour_unlocked(NativeCallContext* c) { g_orig_unlocked(c); force_unlock_in_mirror(c); }
void detour_visible(NativeCallContext* c)  { g_orig_visible(c);  force_unlock_in_mirror(c); }
void detour_flag_set(NativeCallContext* c) { g_orig_flag_set(c); force_unlock_in_mirror(c); }
void detour_lootable(NativeCallContext* c) { g_orig_lootable(c); force_unlock_in_mirror(c); }

bool detour_unlock_check(uint32_t id, const uint8_t* flag, void* transaction)
{
    const bool ok = g_orig_unlock_check(id, flag, transaction);
    if (!ok && mirror_active())
        return true;
    return ok;
}

void detour_insert_outfit(NativeCallContext* c)
{
    uint64_t saved_val = 0;
    bool swapped = false;
    if (c->arg_count >= 2 && c->args && mirror_active()) {
        const uint64_t val = c->args[1];
        if ((val >> 32) == kKitRefTag) {
            const uint32_t kit = static_cast<uint32_t>(val & 0xFFFFFFFFu);
            if (is_mirror_item(kit)) {
                const uint64_t now = GetTickCount64();
                const bool mk = is_makeup_item(kit);
                if (!mk) {
                    // Hair / hair color preview: leave Makeup browse mode, lift revert block, and record normally
                    g_makeup_browsed.store(false, std::memory_order_relaxed);
                    g_block_revert_until_ms.store(0, std::memory_order_relaxed);
                    const uint32_t prev = g_last_preview_item.exchange(kit, std::memory_order_relaxed);
                    g_last_preview_ms.store(now, std::memory_order_relaxed);
                    if (prev != kit)
                        g_last_preview_changed_ms.store(now, std::memory_order_relaxed);
                } else {
                    bool browsed = g_makeup_browsed.load(std::memory_order_relaxed);
                    // Only enter Makeup browse mode when the user actually pressed Left/Right/LB/RB!
                    if (!browsed && (now - g_last_browse_ms.load(std::memory_order_relaxed)) <= 1500ull) {
                        g_makeup_browsed.store(true, std::memory_order_relaxed);
                        g_block_revert_until_ms.store(0, std::memory_order_relaxed);
                        browsed = true;
                    }
                    if (browsed) {
                        const uint32_t prev = g_last_preview_item.exchange(kit, std::memory_order_relaxed);
                        g_last_preview_ms.store(now, std::memory_order_relaxed);
                        if (prev != kit)
                            g_last_preview_changed_ms.store(now, std::memory_order_relaxed);
                    } else {
                        // Not browsing Makeup (Mirror main menu / Hair / Color): keep showing the applied makeup!
                        const uint32_t applied = g_applied_makeup_kit.load(std::memory_order_relaxed);
                        if (applied && applied != kit) {
                            saved_val = val;
                            c->args[1] = (static_cast<uint64_t>(kKitRefTag) << 32) | applied;
                            swapped = true;
                        }
                    }
                }
            }
        }
    }
    g_orig_insert_outfit(c);
    if (swapped)
        c->args[1] = saved_val;
}

void detour_cost_count(NativeCallContext* c)
{
    g_orig_cost_count(c);
    if (mirror_active() && c->arg_count >= 1 && c->args && c->result && is_mirror_item(arg_u32(c, 0))) {
        c->result[0] = 0;
    }
}

void detour_shop_cost(NativeCallContext* c)
{
    g_orig_shop_cost(c);
    if (mirror_active() && c->arg_count >= 1 && c->args && c->result && is_mirror_item(arg_u32(c, 0))) {
        c->result[0] = 0;
    }
}

void detour_buy_award_costs(NativeCallContext* c)
{
    g_orig_buy_award_costs(c);
    if (mirror_active() && c->arg_count >= 1 && c->args && c->result && is_mirror_item(arg_u32(c, 0))) {
        c->result[0] = 0;
    }
}

void detour_validate(NativeCallContext* c)
{
    if (c->arg_count >= 2 && c->args)
        learn_add_record_type(c->args[1]);
    g_orig_validate(c);
    if (c->arg_count >= 1 && c->result && mirror_active() &&
        g_last_preview_item.load(std::memory_order_relaxed) != 0) {
        if (static_cast<uint32_t>(c->result[0]) != 0)
            c->result[0] = 0;
    }
}

void detour_apply_coll(NativeCallContext* c)
{
    if (mirror_active()) {
        const uint32_t item = g_last_preview_item.load(std::memory_order_relaxed);
        const uint32_t inv = (g_last_mirror_shop.load(std::memory_order_relaxed) == kMirrorJason) ? kInvJason : kInvLucia;
        // CRITICAL CASH PROTECTION:
        // If the player hasn't bought this Barber hairstyle/color/makeup yet, NEVER let the
        // vanilla paid purchase transaction run (which can deduct or wipe cash in the Mirror!).
        // Book + equip it directly via _INVENTORY_ADD_ITEM_BY_GUID ($0, never touches cash).
        if (item && g_add_record_type.load(std::memory_order_relaxed) != 0 && inv_item_qty(inv, item) == 0) {
            if (c->result) c->result[0] = 1;
            g_last_apply_ms.store(GetTickCount64(), std::memory_order_relaxed);
            logf("MIRROR_FREE_APPLY: bypassed paid transaction for unowned item 0x%08X (cash protected)", item);
            book_and_equip_now(item, "MIRROR_FREE_APPLY", is_makeup_item(item));
            return;
        }
    }
    g_orig_apply_coll(c);
    if (!mirror_active())
        return;
    const uint32_t item = g_last_preview_item.load(std::memory_order_relaxed);
    if (!item)
        return;
    g_last_apply_ms.store(GetTickCount64(), std::memory_order_relaxed);
    book_and_equip_now(item, "MIRROR_APPLY", is_makeup_item(item));
}

void detour_apply_to_ped(NativeCallContext* c)
{
    if (mirror_active() &&
        g_applied_makeup_kit.load(std::memory_order_relaxed) != 0 &&
        !g_makeup_browsed.load(std::memory_order_relaxed)) {
        const uint64_t until = g_block_revert_until_ms.load(std::memory_order_relaxed);
        if (until != 0 && GetTickCount64() < until) {
            logf("Blocked mirror main-menu makeup revert (keeping 0x%08X)",
                 g_applied_makeup_kit.load(std::memory_order_relaxed));
            return;
        }
    }
    g_orig_apply_to_ped(c);
}

// ---- PE Image Scanner --------------------------------------------------------------------------

uintptr_t find_game_image()
{
    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t addr = 0x10000;
    const uintptr_t max_addr = 0x00007FFFFFFFFFFFull;
    while (addr < max_addr && VirtualQuery(reinterpret_cast<void*>(addr), &mbi, sizeof(mbi))) {
        const uintptr_t next = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (mbi.State == MEM_COMMIT &&
            !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
            (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE)) &&
            mbi.RegionSize >= 0x1000) {
            uint8_t hdr[0x400]{};
            SIZE_T read = 0;
            if (ReadProcessMemory(GetCurrentProcess(), mbi.BaseAddress, hdr, sizeof(hdr), &read) && read >= 0x200) {
                if (hdr[0] == 'M' && hdr[1] == 'Z') {
                    const uint32_t pe_off = *reinterpret_cast<const uint32_t*>(hdr + 0x3C);
                    if (pe_off >= 0x40 && pe_off + 0x100 <= sizeof(hdr) &&
                        std::memcmp(hdr + pe_off, "PE\0\0", 4) == 0) {
                        const uint32_t ts = *reinterpret_cast<const uint32_t*>(hdr + pe_off + 8);
                        const uint32_t img_size = *reinterpret_cast<const uint32_t*>(hdr + pe_off + 0x50);
                        if (ts == kTargetTimestamp && img_size == kTargetImageSize) {
                            const uintptr_t cand = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
                            MEMORY_BASIC_INFORMATION cmbi{};
                            if (VirtualQuery(reinterpret_cast<void*>(cand + kRvaGetItemSubsets), &cmbi, sizeof(cmbi)) &&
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
}

} // namespace

namespace mirror_unlock {

void on_script_frame()
{
    if (g_dress.active || g_pending_equip_item.load(std::memory_order_relaxed) != 0 ||
        g_manual_makeup_press_ms.load(std::memory_order_relaxed) != 0) {
        try_pending_work_on_script_thread();
    }
}

void init(uintptr_t base, LogFn log_fn, PanelOpenFn is_panel_open)
{
    g_ext_log = log_fn;
    g_is_panel_open = is_panel_open;
    g_game_base = base;
    if (!base) return;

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
    ok += hook_one(base, kRvaInsertOutfitItem, "INSERT_OUTFIT_COLLECTION_ITEM",
                   reinterpret_cast<void*>(&detour_insert_outfit), reinterpret_cast<void**>(&g_orig_insert_outfit));
    ok += hook_one(base, kRvaInvValidateItemList, "INVENTORY_VALIDATE_ITEM_LIST",
                   reinterpret_cast<void*>(&detour_validate), reinterpret_cast<void**>(&g_orig_validate));
    ok += hook_one(base, kRvaInvApplyItemCollection, "INVENTORY_APPLY_ITEM_COLLECTION",
                   reinterpret_cast<void*>(&detour_apply_coll), reinterpret_cast<void**>(&g_orig_apply_coll));
    ok += hook_one(base, kRvaApplyInvItemToPed, "APPLY_INVENTORY_ITEM_TO_PED",
                   reinterpret_cast<void*>(&detour_apply_to_ped), reinterpret_cast<void**>(&g_orig_apply_to_ped));
    ok += hook_one(base, kRvaGetAcquireCostsCount, "ITEMDATABASE_GET_ACQUIRE_COSTS_COUNT",
                   reinterpret_cast<void*>(&detour_cost_count), reinterpret_cast<void**>(&g_orig_cost_count));
    ok += hook_one(base, kRvaGetItemShopCost, "ITEMDATABASE_GET_ITEM_SHOP_COST",
                   reinterpret_cast<void*>(&detour_shop_cost), reinterpret_cast<void**>(&g_orig_shop_cost));
    ok += hook_one(base, kRvaFilloutBuyAwardCosts, "ITEMDATABASE_FILLOUT_BUY_AWARD_ACQUIRE_COSTS",
                   reinterpret_cast<void*>(&detour_buy_award_costs), reinterpret_cast<void**>(&g_orig_buy_award_costs));

    uint8_t check_bytes[sizeof(kUnlockCheckCode)]{};
    if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(base + kRvaUnlockCheck), check_bytes,
                          sizeof(check_bytes), &read) &&
        read == sizeof(check_bytes) && std::memcmp(check_bytes, kUnlockCheckCode, sizeof(check_bytes)) == 0) {
        ok += hook_one(base, kRvaUnlockCheck, "engine_unlock_check", reinterpret_cast<void*>(&detour_unlock_check),
                       reinterpret_cast<void**>(&g_orig_unlock_check));
    }

    const MH_STATUS applied = MH_ApplyQueued();
    logf("Integrated MirrorUnlock ready (%d hooks -> %s)", ok, MH_StatusToString(applied));

    HANDLE in_th = CreateThread(nullptr, 0, makeup_input_thread, nullptr, 0, nullptr);
    if (in_th) CloseHandle(in_th);
}

} // namespace mirror_unlock
