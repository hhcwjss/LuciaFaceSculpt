// MirrorUnlock - Clean, minimal safehouse mirror style unlocker (integrated into LuciaFaceSculpt.dll)
// Strictly Mirror-ONLY; zero background polling threads, zero bank/cash/Beauty-Salon/story-flag side effects:
//   1. Redirect Mirror catalog queries (kMirrorLucia/Jason -> kBarberLucia/Jason) and classify items into
//      Hairstyle / Hair Color / Makeup in a strict whitelist (g_mirror_items).
//      Opening a real Barber / Beauty Salon immediately clears mirror_active().
//   2. Allow unlock/visibility queries ONLY for hashes in g_mirror_items (never story/BuckMe flags!),
//      and clear the Mirror hair-length requirement property (0xD35F809F) ONLY for g_mirror_items.
//   3. Zero-delay applying & instant Mirror main-menu display:
//      - Hairstyles / Hair Colors / Creative Styles: triggered 100% by native INVENTORY_APPLY_ITEM_COLLECTION.
//      - Makeup (which vanilla Mirror doesn't wire to APPLY_ITEM_COLLECTION): triggered on script thread
//        with 0ms delay ONLY when A/Enter is pressed while actively previewing a Level-2 Makeup item.
//      - Keeps the applied appearance pre-loaded in memory (g_kept_coll / g_kept_req) so when the Mirror
//        main menu resets via ADD_INVENTORY_ITEM_TO_PED, it re-dresses the Mirror model on the very next
//        frame (0ms load time, zero crash risk!).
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

constexpr uint32_t kKitRefTag       = 0x44E21C90u;
constexpr uint32_t kBookReason      = 0xE4DF46D5u;
constexpr uint32_t kEquipReason     = 0xC2BB4AFAu;
constexpr uint32_t kAnySlot         = 0xA1212100u;
constexpr uint32_t kHairLenPropHash = 0xD35F809Fu;

// Category nodes in Lucia's Barber tree (0x1546FB62)
constexpr bool is_makeup_node(uint32_t node)
{
    return node == 0x114C7BD5u || node == 0x77101E3Fu || node == 0x6EA386E6u || node == 0x847F5FEBu;
}

constexpr bool is_color_node(uint32_t node)
{
    return node == 0x692ECC91u || node == 0xAE2A46D2u || node == 0x99274D80u;
}

// 1. Read-only Mirror catalog hooks
constexpr uint32_t kRvaGetItemSetEntries      = 0x03E8DA00u;
constexpr uint32_t kRvaGetItemSubsets         = 0x03E8DD30u;
constexpr uint32_t kRvaGetItemSubsetEntries   = 0x03E8DCC0u;
constexpr uint32_t kRvaGetItemSourceList      = 0x03E8DC00u;
constexpr uint32_t kRvaIsSourceListItem       = 0x03E8E090u;

// 2. Strictly whitelisted (g_mirror_items ONLY) unlock & Mirror hair-length hooks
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

struct PendingDress {
    bool active = false;
    uint32_t coll = 0;
    uint32_t kit = 0;
    uint64_t ped_lo = 0;
    uint64_t ped_hi = 0;
    uint64_t req_lo = 0;
    uint64_t req_hi = 0;
    uint64_t deadline_ms = 0;
};

// Pre-loaded applied appearance kept alive during the Mirror session for 0ms instant Mirror sync!
struct KeptLook {
    bool ready = false;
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

// ---- Logging & Helpers -------------------------------------------------------------------------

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

// ---- Global State ------------------------------------------------------------------------------

uintptr_t g_game_base = 0;
CollectionLoadFn g_collection_load = nullptr;

std::atomic<uint64_t> g_last_mirror_ms{0};
std::atomic<uint32_t> g_last_mirror_shop{kMirrorLucia};
std::atomic<uint32_t> g_last_preview_item{0};
std::atomic<uint64_t> g_last_apply_ms{0};
std::atomic<uint32_t> g_last_apply_item{0};
std::atomic<uint64_t> g_add_record_type{0};

// Pending free inventory equip (script thread only)
std::atomic<uint32_t> g_pending_equip_item{0};
std::atomic<uint32_t> g_pending_equip_inv{0};
std::atomic<uint64_t> g_pending_equip_deadline_ms{0};
std::atomic<uint64_t> g_last_equip_try_ms{0};

// Latest applied style per category (at most 1 Hair, 1 Color, 1 Makeup)
std::atomic<uint32_t> g_applied_hair{0};
std::atomic<uint32_t> g_applied_color{0};
std::atomic<uint32_t> g_applied_makeup{0};

std::atomic<uint64_t> g_mirror_ped_lo{0};
std::atomic<uint64_t> g_mirror_ped_hi{0};

// Script-thread-only state (no threads, no mutex contention, zero races!)
PendingDress g_dress;
KeptLook g_kept;
int g_instant_sync_countdown = 0; // counts down frames to re-apply g_kept on Mirror main menu (0ms load!)
bool g_prev_a_down = false;
bool g_prev_b_down = false;
bool g_in_level2 = false;         // false = Mirror Level-1 main menu, true = Level-2 sub-menu
bool g_on_main_menu = false;

std::mutex g_items_mutex;
std::unordered_set<uint32_t> g_mirror_items;
std::unordered_set<uint32_t> g_color_items;
std::unordered_set<uint32_t> g_makeup_items;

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

void touch_mirror(uint32_t shop = 0)
{
    g_last_mirror_ms.store(GetTickCount64(), std::memory_order_relaxed);
    if (is_mirror_shop(shop))
        g_last_mirror_shop.store(shop, std::memory_order_relaxed);
}

bool mirror_active()
{
    const uint64_t last = g_last_mirror_ms.load(std::memory_order_relaxed);
    return last != 0 && (GetTickCount64() - last) < 60000ull;
}

bool is_mirror_item(uint32_t item)
{
    if (!item) return false;
    std::lock_guard<std::mutex> lock(g_items_mutex);
    return g_mirror_items.count(item) != 0;
}

bool is_color_item(uint32_t item)
{
    if (!item) return false;
    std::lock_guard<std::mutex> lock(g_items_mutex);
    return g_color_items.count(item) != 0;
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

void release_kept_look()
{
    if (g_kept.coll) {
        uint64_t tmp[4];
        call_native(kRvaReleaseOutfitColl, {g_kept.coll}, tmp);
    }
    g_kept = KeptLook{};
}

void clear_mirror()
{
    g_last_mirror_ms.store(0, std::memory_order_relaxed);
    g_last_preview_item.store(0, std::memory_order_relaxed);
    g_applied_hair.store(0, std::memory_order_relaxed);
    g_applied_color.store(0, std::memory_order_relaxed);
    g_applied_makeup.store(0, std::memory_order_relaxed);
    g_mirror_ped_lo.store(0, std::memory_order_relaxed);
    g_mirror_ped_hi.store(0, std::memory_order_relaxed);
    g_instant_sync_countdown = 0;
    g_in_level2 = false;
    g_on_main_menu = false;
    release_kept_look();
}

// ---- Free Inventory Book + Equip ($0, NEVER touches cash or BuckMe!) ---------------------------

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

bool inv_equip_item(uint32_t inv, uint32_t item)
{
    uint64_t guid[2]{};
    if (!inv_get_guid(inv, item, guid))
        return false;
    uint64_t res[4];
    if (!call_native(kRvaInvEquipItemWithGuid, {inv, reinterpret_cast<uint64_t>(&guid[0]), 1, kEquipReason}, res))
        return false;
    logf("EQUIPPED 0x%08X in inv 0x%08X (free)", item, inv);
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

bool inv_book_item(uint32_t inv, uint32_t item)
{
    const uint64_t rec_type = g_add_record_type.load(std::memory_order_relaxed);
    if (!rec_type)
        return false;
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
    logf("FREE-BOOKED 0x%08X into inv 0x%08X (slot=0x%08X, $0)", item, inv, place.slot);
    return true;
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

void sync_free_inventory_equip(uint32_t item)
{
    const uint32_t inv = (g_last_mirror_shop.load(std::memory_order_relaxed) == kMirrorJason) ? kInvJason : kInvLucia;
    if (inv_item_qty(inv, item) > 0) {
        inv_equip_item(inv, item);
        return;
    }
    if (inv_book_item(inv, item)) {
        if (!inv_equip_item(inv, item)) {
            g_pending_equip_inv.store(inv, std::memory_order_relaxed);
            g_pending_equip_item.store(item, std::memory_order_relaxed);
            g_pending_equip_deadline_ms.store(GetTickCount64() + 3000ull, std::memory_order_relaxed);
            g_last_equip_try_ms.store(0, std::memory_order_relaxed);
        }
    }
}

void poll_pending_equip()
{
    const uint32_t item = g_pending_equip_item.load(std::memory_order_relaxed);
    if (!item) return;
    const uint64_t now = GetTickCount64();
    if (now < g_last_equip_try_ms.load(std::memory_order_relaxed) + 40ull)
        return;
    g_last_equip_try_ms.store(now, std::memory_order_relaxed);
    if (now > g_pending_equip_deadline_ms.load(std::memory_order_relaxed)) {
        g_pending_equip_item.store(0, std::memory_order_relaxed);
        return;
    }
    const uint32_t inv = g_pending_equip_inv.load(std::memory_order_relaxed);
    if (inv_equip_item(inv, item)) {
        g_pending_equip_item.store(0, std::memory_order_relaxed);
    }
}

// ---- Direct Style Apply: Free Inventory Equip + PERSCHAR + Dress BOTH Peds + Keep Pre-Loaded ---

void apply_kept_look_instant()
{
    if (!g_kept.ready)
        return;
    uint64_t res[4]{};
    const uint64_t m_lo = g_mirror_ped_lo.load(std::memory_order_relaxed);
    const uint64_t m_hi = g_mirror_ped_hi.load(std::memory_order_relaxed);
    if (m_lo || m_hi) {
        call_native(kRvaApplyInvItemToPed, {m_lo, m_hi, g_kept.req_lo, g_kept.req_hi, 0}, res);
    }
    if (call_native(kRvaPlayerPedId, {}, res) && (res[0] || res[1])) {
        if (res[0] != m_lo || res[1] != m_hi) {
            uint64_t r2[4]{};
            call_native(kRvaApplyInvItemToPed, {res[0], res[1], g_kept.req_lo, g_kept.req_hi, 0}, r2);
        }
    }
}

void start_apply_style(uint32_t style_kit, const char* trigger)
{
    if (!style_kit || !g_collection_load)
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

    if (is_makeup_item(style_kit))
        g_applied_makeup.store(style_kit, std::memory_order_relaxed);
    else if (is_color_item(style_kit))
        g_applied_color.store(style_kit, std::memory_order_relaxed);
    else
        g_applied_hair.store(style_kit, std::memory_order_relaxed);

    // Step 0: Book & equip in player INVENTORY for $0 (zero money/bank touched!)
    sync_free_inventory_equip(style_kit);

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

    // Step 1: Copy current ped outfit + insert latest Hair / Color / Makeup -> persist to PERSCHAR
    call_native(kRvaCopyPedOutfitToColl, {ped_lo, ped_hi, coll}, res);
    const uint32_t h = g_applied_hair.load(std::memory_order_relaxed);
    const uint32_t c = g_applied_color.load(std::memory_order_relaxed);
    const uint32_t m = g_applied_makeup.load(std::memory_order_relaxed);
    if (h) call_orig_insert_outfit(coll, (static_cast<uint64_t>(kKitRefTag) << 32) | h);
    if (c) call_orig_insert_outfit(coll, (static_cast<uint64_t>(kKitRefTag) << 32) | c);
    if (m) call_orig_insert_outfit(coll, (static_cast<uint64_t>(kKitRefTag) << 32) | m);

    if (call_native(kRvaPlayerIndex, {}, res)) {
        const uint64_t player = res[0];
        if (call_native(kRvaPlayerCharHash, {player}, res)) {
            const uint32_t who = static_cast<uint32_t>(res[0]);
            if (who && call_native(kRvaActivePerscharOutfit, {who, 0}, res)) {
                const uint32_t active_outfit = static_cast<uint32_t>(res[0]);
                if (active_outfit) {
                    call_native(kRvaCopyCollToPerschar, {who, coll, active_outfit}, res);
                }
            }
        }
    }

    // Step 2: Async-load outfit appearance and dress onto BOTH player ped AND Mirror preview ped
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
    g_dress.ped_lo = ped_lo;
    g_dress.ped_hi = ped_hi;
    g_dress.req_lo = res[0];
    g_dress.req_hi = res[1] & 0xFFFFFFFFull;
    g_dress.deadline_ms = now + 5000ull;
    logf("[%s] Applying 0x%08X (H=0x%08X C=0x%08X M=0x%08X)", trigger, style_kit, h, c, m);
}

void poll_apply_style()
{
    if (!g_dress.active)
        return;
    uint64_t res[4];
    if (call_native(kRvaHasOutfitReqLoaded, {g_dress.req_lo, g_dress.req_hi}, res) && (res[0] & 0xFF) != 0) {
        uint64_t r1[4]{}, r2[4]{};
        call_native(kRvaApplyInvItemToPed, {g_dress.ped_lo, g_dress.ped_hi, g_dress.req_lo, g_dress.req_hi, 0}, r1);
        const uint64_t m_lo = g_mirror_ped_lo.load(std::memory_order_relaxed);
        const uint64_t m_hi = g_mirror_ped_hi.load(std::memory_order_relaxed);
        int ok2 = -1;
        if ((m_lo || m_hi) && (m_lo != g_dress.ped_lo || m_hi != g_dress.ped_hi)) {
            call_native(kRvaApplyInvItemToPed, {m_lo, m_hi, g_dress.req_lo, g_dress.req_hi, 0}, r2);
            ok2 = static_cast<int>(r2[0] & 0xFF);
        }

        // Keep this loaded appearance alive in g_kept (release previous g_kept) for 0ms Mirror sync!
        release_kept_look();
        g_kept.ready = true;
        g_kept.coll = g_dress.coll;
        g_kept.req_lo = g_dress.req_lo;
        g_kept.req_hi = g_dress.req_hi;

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

// Script-thread-only per-frame check (zero background thread, zero delay timers!):
// 1. Detects A/Enter rising edge ONLY when actively previewing a Level-2 Makeup item (0ms apply!).
// 2. Detects B/Esc rising edge to leave a sub-menu -> clears preview and keeps Mirror main menu synced in 0ms!
void poll_mirror_script_frame()
{
    if (!mirror_active()) {
        g_prev_a_down = false;
        g_prev_b_down = false;
        if (g_kept.ready || g_last_preview_item.load(std::memory_order_relaxed) != 0) {
            clear_mirror();
        }
        return;
    }

    if (g_is_panel_open && g_is_panel_open()) {
        g_prev_a_down = false;
        g_prev_b_down = false;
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
    // - On Level-1 Mirror main menu -> exiting Mirror completely.
    if (b_down && !g_prev_b_down) {
        g_last_preview_item.store(0, std::memory_order_relaxed);
        if (g_in_level2) {
            g_in_level2 = false;
            g_on_main_menu = true;
            if (g_kept.ready) {
                g_instant_sync_countdown = 12; // re-apply pre-loaded look cleanly across the transition frames
            }
        } else {
            // Exiting the Mirror completely from Level-1 main menu -> cleanly reset state immediately!
            clear_mirror();
            return;
        }
    }

    // A/Enter pressed:
    // - On Level-1 main menu (!g_in_level2): ONLY enters Level-2 sub-menu, NEVER applies anything!
    // - Inside Level-2 sub-menu (g_in_level2):
    //     * Hairstyles / Hair Colors / Creative Styles -> handled by native INVENTORY_APPLY_ITEM_COLLECTION.
    //     * Makeup ONLY -> applies immediately here at 0ms!
    if (a_down && !g_prev_a_down) {
        if (!g_in_level2) {
            g_in_level2 = true;
            g_on_main_menu = false;
            g_instant_sync_countdown = 0;
        } else {
            const uint32_t cur = g_last_preview_item.load(std::memory_order_relaxed);
            if (cur && is_makeup_item(cur)) {
                start_apply_style(cur, "MAKEUP_ACCEPT");
            }
        }
    }

    g_prev_a_down = a_down;
    g_prev_b_down = b_down;

    // 0ms pre-loaded Mirror main-menu sync (applies immediately on frame +1, +4, +8 after Mirror reset!)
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
            clear_mirror();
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
        clear_mirror();
        g_orig_set_entries(c);
        return;
    }
    if (is_mirror_shop(type32)) {
        touch_mirror(type32);
        const bool mk = is_makeup_node(node);
        const bool col = is_color_node(node);
        c->args[0] = mirror_to_barber(type32);
        g_orig_set_entries(c);
        c->args[0] = orig_type;
        if (c->result) {
            const auto* span = reinterpret_cast<const SetEntrySpan*>(c->result);
            if (span->entries && span->count > 0 && span->count < 10000 && span->stride == sizeof(SetEntry)) {
                std::lock_guard<std::mutex> lock(g_items_mutex);
                for (uint32_t i = 0; i < span->count; ++i) {
                    const uint32_t it = span->entries[i].item;
                    g_mirror_items.insert(it);
                    if (mk)  g_makeup_items.insert(it);
                    if (col) g_color_items.insert(it);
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

// Strictly whitelist to known Mirror appearance items (g_mirror_items) ONLY!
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

// Mirror-ONLY hair-length requirement bypass (strictly prop 0xD35F809F on g_mirror_items ONLY).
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
        if (inv == kInvLucia || inv == kInvJason) {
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
// Captures the Mirror preview ped handle, and when the Mirror main menu resets it via
// ADD_INVENTORY_ITEM_TO_PED, immediately triggers our pre-loaded 0ms g_kept look sync!
void detour_add_to_ped(NativeCallContext* c)
{
    g_orig_add_to_ped(c);
    if (mirror_active() && c->arg_count >= 2 && c->args && (c->args[0] || c->args[1])) {
        uint64_t res[4]{};
        if (call_native(kRvaPlayerPedId, {}, res)) {
            if (c->args[0] != res[0] || c->args[1] != res[1]) {
                g_mirror_ped_lo.store(c->args[0], std::memory_order_relaxed);
                g_mirror_ped_hi.store(c->args[1], std::memory_order_relaxed);
            }
        }
        if (g_on_main_menu && g_kept.ready) {
            g_instant_sync_countdown = 12;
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
}

} // namespace

namespace mirror_unlock {

void on_script_frame()
{
    if (g_dress.active) {
        poll_apply_style();
    }
    if (g_pending_equip_item.load(std::memory_order_relaxed) != 0) {
        poll_pending_equip();
    }
    poll_mirror_script_frame();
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

    uint8_t check_bytes[sizeof(kUnlockCheckCode)]{};
    if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(base + kRvaUnlockCheck), check_bytes,
                          sizeof(check_bytes), &read) &&
        read == sizeof(check_bytes) && std::memcmp(check_bytes, kUnlockCheckCode, sizeof(check_bytes)) == 0) {
        ok += hook_one(base, kRvaUnlockCheck, "engine_unlock_check", reinterpret_cast<void*>(&detour_unlock_check),
                       reinterpret_cast<void**>(&g_orig_unlock_check));
    }

    const MH_STATUS applied = MH_ApplyQueued();
    logf("Integrated MirrorUnlock ready (0ms preloaded sync + script-thread makeup, %d hooks -> %s)",
         ok, MH_StatusToString(applied));
}

} // namespace mirror_unlock
