// karma_control.asi  --  ViceHook plugin for Karma Control.
//
// See and edit karma/sanity for the character you play, lock it, switch how karma counts
// (Normal / Halted / Psycho / Inverted) and log every karma event.

#include "main.h"
#include "nativecaller.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <cwchar>
#include <cmath>

// Pad button codes (winuser.h has them for _WIN32_WINNT >= 0x0604; define them for older SDK settings).
#ifndef VK_GAMEPAD_A
#define VK_GAMEPAD_A 0xC3
#define VK_GAMEPAD_B 0xC4
#define VK_GAMEPAD_RIGHT_SHOULDER 0xC7
#define VK_GAMEPAD_DPAD_UP 0xCB
#define VK_GAMEPAD_DPAD_DOWN 0xCC
#define VK_GAMEPAD_DPAD_LEFT 0xCD
#define VK_GAMEPAD_DPAD_RIGHT 0xCE
#endif

// ---------------------------------------------------------------------------
// Game constants
// ---------------------------------------------------------------------------
static const uintptr_t kManagerGlobal = 0xA94B7A8;
static const uintptr_t kApplyRva = 0x2848910;
static const uint8_t kApplyPrologue[19] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, // push r15..rbx
    0x48, 0x81, 0xEC, 0x58, 0x01, 0x00, 0x00                                // sub rsp, 0x158
};
static const uintptr_t kRecordLookupRva = 0x1B36C20; // (u32 key) -> record*

// The game's set-condition function. It is NOT hooked here; its bytes are only compared, because
// they contain "call rva 0x1B36C20" (E8 34 70 62 FD at +7), which proves the record lookup above.
static const uintptr_t kSetConditionRva = 0x450FBE0;
static const uint8_t kSetConditionBody[29] = {
    0x56, 0x48, 0x83, 0xEC, 0x20, 0x89, 0xD6, 0xE8, 0x34, 0x70, 0x62, 0xFD, 0x48, 0x85, 0xC0,
    0x74, 0x06, 0x89, 0xB0, 0x48, 0x01, 0x00, 0x00, 0x48, 0x83, 0xC4, 0x20, 0x5E, 0xC3
};

static const uintptr_t kLevelFnRva = 0x51CCC70; // (float karma) -> int level; diagnostic only

// Events that carry mod changes through apply. Both have flag field +0x10 = 0, so the game's
// level-based adjustment passes the amount through unchanged.
static const uint32_t kNegEvent = 0x483D975D; // table -2, fired by the game itself
static const uint32_t kPosEvent = 0x8A530A2D; // table +1, flags 0

static const float KARMA_MIN = -100.0f, KARMA_MAX = 10.0f; // measured game clamp

// Record keys and the player-character hashes that map to them.
static const uint32_t kKeyLucia = 0x2FE5AF54u, kKeyJason = 0x257E5BACu;
static const uint32_t kHashLucia = 0xD058819Fu, kHashJason = 0x072B3FF4u;
static const uint64_t kNativeGetPlayerCharacterHash = 0x6BB683FC651CCE47ull; // PLAYER::VI_GET_PLAYER_CHARACTER_HASH(int)

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
static CRITICAL_SECTION g_logLock;
static FILE* g_log = nullptr;
static HMODULE g_module = nullptr;
static uintptr_t g_base = 0;
static bool g_active = false;     // karma code found, apply hooked
static bool g_lookupOk = false;   // record lookup verified
static wchar_t g_iniPath[MAX_PATH];

static void Log(const char* fmt, ...) {
    EnterCriticalSection(&g_logLock);
    if (g_log) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        fprintf(g_log, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
        va_list a;
        va_start(a, fmt);
        vfprintf(g_log, fmt, a);
        va_end(a);
        fputc('\n', g_log);
        fflush(g_log);
    }
    LeaveCriticalSection(&g_logLock);
}

static const char* CharName(uint32_t key) {
    if (key == kKeyLucia) return "Lucia";
    if (key == kKeyJason) return "Jason";
    return "other";
}

// ---------------------------------------------------------------------------
// Table dump (debug=1). All reads guarded.
// ---------------------------------------------------------------------------
static bool ReadU64(uintptr_t a, uintptr_t* out) {
    __try { *out = *reinterpret_cast<uintptr_t*>(a); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static void HexWords(const uint8_t* e, int bytes, char* out, size_t cap) {
    size_t n = 0;
    out[0] = 0;
    for (int i = 0; i + 4 <= bytes && n + 40 < cap; i += 4) {
        uint32_t u; float f;
        memcpy(&u, e + i, 4);
        memcpy(&f, e + i, 4);
        n += snprintf(out + n, cap - n, " +%02X=%08X(%g)", i, u, (double)f);
    }
}

template <typename F>
static int WalkMap(uintptr_t groups, uint32_t groupCount, uint32_t stride, uint32_t esize, F fn) {
    int found = 0;
    groupCount &= 0x0FFFFFFF;
    if (!groups || groupCount == 0 || groupCount > 65536) return -1;
    for (uint32_t g = 0; g < groupCount; ++g) {
        const uint8_t* grp = reinterpret_cast<const uint8_t*>(groups + uintptr_t(g) * stride);
        for (int s = 0; s < 16; ++s) {
            if (grp[s] & 0x80) continue; // empty / deleted
            fn(grp + 16 + s * esize);
            ++found;
        }
    }
    return found;
}

static void DumpTablesUnsafe(uintptr_t config) {
    uint32_t outerGroups = *reinterpret_cast<uint32_t*>(config + 0x00);
    uintptr_t outerPtr = *reinterpret_cast<uintptr_t*>(config + 0x08);
    Log("=== map A (state -> event -> 28-byte entry): %u groups at %p", outerGroups, (void*)outerPtr);
    int n = WalkMap(outerPtr, outerGroups, 0x190, 24, [](const uint8_t* e) {
        uint32_t state = *reinterpret_cast<const uint32_t*>(e + 0x00);
        uint32_t innerGroups = *reinterpret_cast<const uint32_t*>(e + 0x08);
        uintptr_t innerPtr = *reinterpret_cast<const uintptr_t*>(e + 0x10);
        Log("state %08X: %u inner groups", state, innerGroups);
        int m = WalkMap(innerPtr, innerGroups, 0x1D0, 28, [state](const uint8_t* ie) {
            char buf[512];
            HexWords(ie, 28, buf, sizeof(buf));
            Log("  A state=%08X event=%08X%s", state, *reinterpret_cast<const uint32_t*>(ie), buf);
        });
        Log("state %08X: %d events", state, m);
    });
    Log("map A: %d states", n);

    uint32_t bGroups = *reinterpret_cast<uint32_t*>(config + 0x10);
    uintptr_t bPtr = *reinterpret_cast<uintptr_t*>(config + 0x18);
    Log("=== map B (event -> condition list): %u groups at %p", bGroups, (void*)bPtr);
    n = WalkMap(bPtr, bGroups, 0x190, 24, [](const uint8_t* e) {
        char buf[512];
        HexWords(e, 24, buf, sizeof(buf));
        uint32_t count = *reinterpret_cast<const uint32_t*>(e + 0x0C);
        const uint32_t* list = *reinterpret_cast<const uint32_t* const*>(e + 0x10);
        char lb[400]; size_t k = 0; lb[0] = 0;
        for (uint32_t i = 0; list && i < count && i < 24 && k + 12 < sizeof(lb); ++i)
            k += snprintf(lb + k, sizeof(lb) - k, " %08X", list[i]);
        Log("  B event=%08X%s list[%u]:%s", *reinterpret_cast<const uint32_t*>(e), buf, count, lb);
    });
    Log("map B: %d events", n);
}

static void DumpTables(uintptr_t config) {
    __try { DumpTablesUnsafe(config); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("!! fault while walking tables (layout differs from expectation)"); }
}

// ---------------------------------------------------------------------------
// Settings: karma.ini next to ViceHook.dll, re-read whenever the file changes.
//   [karma]  negative_multiplier / positive_multiplier
//   [events] <event id hex> = <multiplier>               (overrides the above)
//   [menu]   toggle_key (decimal virtual-key code, 118 = F7), step, lock
//   [lock]   <character key hex> = <locked score>
// ---------------------------------------------------------------------------
static volatile float g_negMult = 1.0f;
static volatile float g_posMult = 1.0f;
static volatile bool g_debug = false;
struct Override { uint32_t id; float mult; };
static Override g_over[1024];
static volatile LONG g_overCount = 0;
static SRWLOCK g_overLock = SRWLOCK_INIT;
static FILETIME g_iniTime = {};

static const char* kDefaultIni =
    "; karma.ini  --  read by karma_control.asi, re-read automatically when you save this file.\r\n"
    "; Every karma change is multiplied before the game applies it.\r\n"
    ";   0 = no change at all, 1 = vanilla, 0.5 = half, 2 = double, -1 = reversed.\r\n"
    "; The in-game Karma menu (Mode: Normal/Halted/Psycho/Inverted) writes these two lines.\r\n"
    "[karma]\r\n"
    "negative_multiplier=1\r\n"
    "positive_multiplier=1\r\n"
    "\r\n"
    "; Per-event overrides (event id from karma_control.log = multiplier). Example:\r\n"
    "; 483D975D=0\r\n"
    "[events]\r\n"
    "\r\n"
    "; toggle_key: Windows virtual-key code in decimal that opens the menu (118 = F7).\r\n"
    "[menu]\r\n"
    "toggle_key=118\r\n"
    "step=10\r\n"
    "lock=0\r\n"
    "\r\n"
    "; debug=1 also logs the game's whole karma event table on every load and the tier borders.\r\n"
    "[debug]\r\n"
    "debug=0\r\n";

static float ReadFloat(const wchar_t* sec, const wchar_t* key, float def) {
    wchar_t buf[64];
    GetPrivateProfileStringW(sec, key, L"", buf, 64, g_iniPath);
    if (!buf[0]) return def;
    return static_cast<float>(_wtof(buf));
}

static void LoadIni(bool force) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(g_iniPath, GetFileExInfoStandard, &fa)) {
        FILE* f = nullptr;
        if (_wfopen_s(&f, g_iniPath, L"wb") == 0 && f) { fputs(kDefaultIni, f); fclose(f); }
        if (!GetFileAttributesExW(g_iniPath, GetFileExInfoStandard, &fa)) return;
        force = true;
    }
    if (!force && CompareFileTime(&fa.ftLastWriteTime, &g_iniTime) == 0) return;
    g_iniTime = fa.ftLastWriteTime;

    float neg = ReadFloat(L"karma", L"negative_multiplier", 1.0f);
    float pos = ReadFloat(L"karma", L"positive_multiplier", 1.0f);
    g_debug = ReadFloat(L"debug", L"debug", 0.0f) != 0.0f;

    static wchar_t keys[32768];
    DWORD n = GetPrivateProfileStringW(L"events", nullptr, L"", keys, 32768, g_iniPath);
    static Override tmp[1024];
    LONG count = 0;
    for (wchar_t* k = keys; k < keys + n && *k && count < 1024; k += wcslen(k) + 1) {
        wchar_t* end = nullptr;
        unsigned long id = wcstoul(k, &end, 16);
        if (end == k) continue;
        tmp[count].id = static_cast<uint32_t>(id);
        tmp[count].mult = ReadFloat(L"events", k, 1.0f);
        ++count;
    }
    AcquireSRWLockExclusive(&g_overLock);
    g_negMult = neg; g_posMult = pos;
    memcpy(g_over, tmp, sizeof(Override) * count);
    g_overCount = count;
    ReleaseSRWLockExclusive(&g_overLock);
    Log("settings: negative x%g, positive x%g, %ld per-event override(s)%s", (double)neg, (double)pos, count,
        g_debug ? ", debug on" : "");
}

static float MultiplierFor(uint32_t eventId, float amount, bool* overridden) {
    AcquireSRWLockShared(&g_overLock);
    float m = amount < 0 ? g_negMult : g_posMult;
    *overridden = false;
    for (LONG i = 0; i < g_overCount; ++i)
        if (g_over[i].id == eventId) { m = g_over[i].mult; *overridden = true; break; }
    ReleaseSRWLockShared(&g_overLock);
    return m;
}

static void WriteIniInt(const wchar_t* sec, const wchar_t* key, int v) {
    wchar_t b[32];
    swprintf_s(b, L"%d", v);
    WritePrivateProfileStringW(sec, key, b, g_iniPath);
}

// ---------------------------------------------------------------------------
// Karma hook on apply(record, event, amount): multiplier + log.
// ---------------------------------------------------------------------------
typedef void (*ApplyFn)(void* record, uint32_t eventId, float amount);
static ApplyFn g_origApply = nullptr;
static uint8_t* g_applyTarget = nullptr;
static uint8_t g_applySaved[14];
static bool g_applyHooked = false;

static void HookApply(void* record, uint32_t eventId, float amountIn) {
    bool overridden = false;
    float mult = MultiplierFor(eventId, amountIn, &overridden);
    float amount = amountIn * mult;
    uint32_t key = 0, state = 0, cond = 0;
    float before = 0.f, after = 0.f;
    bool ok = false;
    __try {
        auto r = reinterpret_cast<uint8_t*>(record);
        key = *reinterpret_cast<uint32_t*>(r + 0x004);
        state = *reinterpret_cast<uint32_t*>(r + 0x140);
        before = *reinterpret_cast<float*>(r + 0x144);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}

    g_origApply(record, eventId, amount);

    if (ok) {
        __try {
            auto r = reinterpret_cast<uint8_t*>(record);
            after = *reinterpret_cast<float*>(r + 0x144);
            cond = *reinterpret_cast<uint32_t*>(r + 0x148);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        Log("EVENT %08X  %s(%08X) state=%08X game_amount=%g x%g%s -> applied=%g  karma %.3f -> %.3f  cond=%u%s",
            eventId, CharName(key), key, state, (double)amountIn, (double)mult, overridden ? " (override)" : "",
            (double)amount, (double)before, (double)after, cond,
            (mult == 0.0f && after != before) ? "  !! CHANGED ANYWAY" : "");
    } else {
        Log("EVENT %08X  record=%p (unreadable) game_amount=%g x%g", eventId, record, (double)amountIn, (double)mult);
    }
}

static bool BytesMatch(uintptr_t addr, const uint8_t* expect, size_t len) {
    __try { return memcmp(reinterpret_cast<void*>(addr), expect, len) == 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool InstallApplyHook() {
    uint8_t* target = reinterpret_cast<uint8_t*>(g_base + kApplyRva);
    if (!BytesMatch(reinterpret_cast<uintptr_t>(target), kApplyPrologue, sizeof(kApplyPrologue))) {
        char buf[128]; size_t n = 0;
        __try {
            for (size_t i = 0; i < 24; ++i) n += snprintf(buf + n, sizeof(buf) - n, "%02X ", target[i]);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        buf[n < sizeof(buf) ? n : sizeof(buf) - 1] = 0;
        Log("!! apply prologue differs, NOT hooking (different game build?). found: %s", n ? buf : "(unreadable)");
        return false;
    }
    // Trampoline: the original whole instructions (no rip-relative ones), then jmp back.
    uint8_t* tramp = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!tramp) { Log("!! VirtualAlloc failed"); return false; }
    const size_t len = sizeof(kApplyPrologue);
    memcpy(tramp, kApplyPrologue, len);
    uint8_t* j = tramp + len;
    j[0] = 0xFF; j[1] = 0x25; *reinterpret_cast<uint32_t*>(j + 2) = 0;          // jmp [rip+0]
    *reinterpret_cast<uint64_t*>(j + 6) = reinterpret_cast<uint64_t>(target + len);
    g_origApply = reinterpret_cast<ApplyFn>(tramp);

    uint8_t patch[14];
    patch[0] = 0xFF; patch[1] = 0x25; *reinterpret_cast<uint32_t*>(patch + 2) = 0;
    *reinterpret_cast<uint64_t*>(patch + 6) = reinterpret_cast<uint64_t>(&HookApply);

    memcpy(g_applySaved, target, sizeof(g_applySaved));
    DWORD old;
    if (!VirtualProtect(target, sizeof(patch), PAGE_EXECUTE_READWRITE, &old)) { Log("!! VirtualProtect failed"); return false; }
    memcpy(target, patch, sizeof(patch));
    VirtualProtect(target, sizeof(patch), old, &old);
    FlushInstructionCache(GetCurrentProcess(), target, sizeof(patch));
    g_applyTarget = target;
    g_applyHooked = true;
    Log("hooked apply at %p (rva 0x%llX)", target, (unsigned long long)kApplyRva);
    return true;
}

// Put the game's bytes back (ViceHook hot reload unloads this DLL, and the detour lives in it).
static void RemoveApplyHook() {
    if (!g_applyHooked || !g_applyTarget) return;
    DWORD old;
    if (VirtualProtect(g_applyTarget, sizeof(g_applySaved), PAGE_EXECUTE_READWRITE, &old)) {
        memcpy(g_applyTarget, g_applySaved, sizeof(g_applySaved));
        VirtualProtect(g_applyTarget, sizeof(g_applySaved), old, &old);
        FlushInstructionCache(GetCurrentProcess(), g_applyTarget, sizeof(g_applySaved));
    }
    g_applyHooked = false;
    // The trampoline is left allocated on purpose: a thread may still be inside it.
}

// ---------------------------------------------------------------------------
// Karma records
// ---------------------------------------------------------------------------
static void* LookupRecord(uint32_t key) {
    if (!g_lookupOk) return nullptr;
    __try {
        return reinterpret_cast<void* (*)(uint32_t)>(g_base + kRecordLookupRva)(key);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

static bool ReadKarma(void* rec, float* v, uint32_t* cond) {
    __try {
        auto r = reinterpret_cast<uint8_t*>(rec);
        *v = *reinterpret_cast<float*>(r + 0x144);
        *cond = *reinterpret_cast<uint32_t*>(r + 0x148);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool WriteCondition(void* rec, uint32_t cond) {
    __try {
        *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(rec) + 0x148) = cond;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The key of the character you are playing, or 0 when not in game.
static uint32_t CurrentKey() {
    uint32_t h = static_cast<uint32_t>(vh::invoke<int>(kNativeGetPlayerCharacterHash, 0));
    if (h == kHashLucia) return kKeyLucia;
    if (h == kHashJason) return kKeyJason;
    return 0;
}
static int CharIndex(uint32_t key) { return key == kKeyLucia ? 0 : key == kKeyJason ? 1 : -1; }

// DIAGNOSTIC (debug=1): where the game's level function changes, once.
static void LogLevelThresholds() {
    static bool done = false;
    if (done) return;
    done = true;
    __try {
        auto levelOf = reinterpret_cast<int (*)(float)>(g_base + kLevelFnRva);
        int prev = levelOf(-100.0f);
        Log("LEVELS: at -100.00 level %d", prev);
        for (int i = -4000; i <= 400; ++i) {
            float v = i * 0.025f;
            int l = levelOf(v);
            if (l != prev) { Log("LEVELS: from %.3f level %d (was %d)", (double)v, l, prev); prev = l; }
        }
        Log("LEVELS: done");
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("!! level function faulted"); }
}

// Change karma through the game's own apply function (bypassing the multiplier), so the HUD
// follows like for a real event. Returns true when the score moved.
static bool RequestKarma(uint32_t key, float target, const char* why) {
    void* rec = LookupRecord(key);
    float before; uint32_t cond;
    if (!rec || !g_origApply || !ReadKarma(rec, &before, &cond)) {
        Log("MOD %s(%08X): no karma record, nothing changed", CharName(key), key);
        return false;
    }
    if (g_debug) LogLevelThresholds();
    if (target < KARMA_MIN) target = KARMA_MIN;
    if (target > KARMA_MAX) target = KARMA_MAX;
    float delta = target - before;
    if (std::fabs(delta) < 0.001f) return false;
    uint32_t ev = delta > 0 ? kPosEvent : kNegEvent;
    __try {
        g_origApply(rec, ev, delta);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log("!! apply faulted for %s(%08X)", CharName(key), key);
        return false;
    }
    float after = before; uint32_t c2;
    ReadKarma(rec, &after, &c2);
    Log("MOD %s(%08X) [%s]: asked %.3f, via event %08X amount %+g: karma %.3f -> %.3f%s", CharName(key), key, why,
        (double)target, ev, (double)delta, (double)before, (double)after,
        after == before ? "  !! game refused (no change)" : "");
    return after != before;
}

// ---------------------------------------------------------------------------
// Modes: 0 = halt (x0, x0), 1 = vanilla (x1, x1), 2 = psycho (losses x-1, gains x1),
// 3 = inverted (losses x-1, gains x-1). Written into karma.ini [karma].
// ---------------------------------------------------------------------------
static const int kModeOrder[4] = { 1, 0, 2, 3 };
static const char* ModeLabel(int mode) {
    switch (mode) {
        case 0: return "Halted (nothing counts)";
        case 1: return "Normal";
        case 2: return "Psycho (crimes raise karma)";
        case 3: return "Inverted (crimes raise, good deeds lower)";
        default: return "Custom (karma.ini)";
    }
}
static const char* ModeShort(int mode) {
    switch (mode) {
        case 0: return "Halted";
        case 1: return "Normal";
        case 2: return "Psycho";
        case 3: return "Inverted";
        default: return "Custom";
    }
}
static int CurrentMode() {
    float n = g_negMult, p = g_posMult;
    if (n == 0.0f && p == 0.0f) return 0;
    if (n == 1.0f && p == 1.0f) return 1;
    if (n == -1.0f && p == 1.0f) return 2;
    if (n == -1.0f && p == -1.0f) return 3;
    return -1;
}
static void SetMode(int mode) {
    const wchar_t* neg = L"1";
    const wchar_t* pos = L"1";
    if (mode == 0) { neg = L"0"; pos = L"0"; }
    else if (mode == 2) { neg = L"-1"; pos = L"1"; }
    else if (mode == 3) { neg = L"-1"; pos = L"-1"; }
    WritePrivateProfileStringW(L"karma", L"negative_multiplier", neg, g_iniPath);
    WritePrivateProfileStringW(L"karma", L"positive_multiplier", pos, g_iniPath);
    Log("menu switch: %s", ModeLabel(mode));
    LoadIni(true);
}

// ---------------------------------------------------------------------------
// Menu model
// ---------------------------------------------------------------------------
struct Tier { const char* name; float top; float jump; uint32_t color; };
static const Tier kTiers[4] = { // worst to best; top = highest score still in the tier (measured borders)
    { "Psychopathic", -71.0f, -85.0f, 0xB3261EFF },
    { "Ruthless",     -41.0f, -55.0f, 0xD9731AFF },
    { "Hardened",     -11.0f, -25.0f, 0xD9B21AFF },
    { "Professional", 10.0f,   0.0f,  0x3FAE5AFF },
};
static int TierIndex(float v) {
    for (int i = 0; i < 4; ++i) if (v <= kTiers[i].top) return i;
    return 3;
}

static const int kSteps[4] = { 1, 5, 10, 25 };
static int g_step = 10;
static bool g_lockOn = false;
static float g_lockVal[2] = { 0, 0 };
static bool g_lockHas[2] = { false, false };
static float g_original[2] = { 0, 0 };
static bool g_originalHas[2] = { false, false };

static const char* kIrrLabel[4] = { "none", "1st warning", "2nd warning", "IRREDEEMABLE" };

enum Row { R_KARMA, R_STEP, R_JUMP, R_MODE, R_LOCK, R_IRR, R_COUNT };
static int g_sel = 0;
static bool g_open = false;
static bool g_rbHeld = false;
static int g_toggleKey = VK_F7;

// Jump targets: 0..3 tiers, 4 best, 5 worst, 6 score at load.
static const int kJumpCount = 7;
static int g_jump = 0;
static const char* JumpName(int i) {
    static const char* n[7] = { "Professional", "Hardened", "Ruthless", "Psychopathic", "Best possible", "Worst possible", "Score at load" };
    return n[i];
}
static bool JumpValue(int i, int ci, float* out) {
    switch (i) {
        case 0: *out = 0.0f; return true;
        case 1: *out = -25.0f; return true;
        case 2: *out = -55.0f; return true;
        case 3: *out = -85.0f; return true;
        case 4: *out = KARMA_MAX; return true;
        case 5: *out = KARMA_MIN; return true;
        default:
            if (ci >= 0 && g_originalHas[ci]) { *out = g_original[ci]; return true; }
            return false;
    }
}

struct Act { int row; int dir; bool pressed; };
static Act g_queue[32];
static int g_queueN = 0;
static void Enqueue(int row, int dir, bool pressed) {
    if (g_queueN < 32) g_queue[g_queueN++] = Act{ row, dir, pressed };
}

// Current readout, refreshed by the script loop.
struct View {
    bool inGame = false;
    uint32_t key = 0;
    float karma = 0;
    uint32_t cond = 0;
};
static View g_view;

static void Notify(const char* fmt, ...) {
    char b[160];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof(b), fmt, a);
    va_end(a);
    showNotification(b);
}

static void SaveLock() {
    WriteIniInt(L"menu", L"lock", g_lockOn ? 1 : 0);
    for (int i = 0; i < 2; ++i) {
        if (!g_lockHas[i]) continue;
        wchar_t k[16], v[32];
        swprintf_s(k, L"%08X", i == 0 ? kKeyLucia : kKeyJason);
        swprintf_s(v, L"%g", (double)g_lockVal[i]);
        WritePrivateProfileStringW(L"lock", k, v, g_iniPath);
    }
}

static void LoadMenuSettings() {
    int step = GetPrivateProfileIntW(L"menu", L"step", 10, g_iniPath);
    g_step = 10;
    for (int s : kSteps) if (s == step) g_step = s;
    g_lockOn = GetPrivateProfileIntW(L"menu", L"lock", 0, g_iniPath) != 0;
    int tk = GetPrivateProfileIntW(L"menu", L"toggle_key", VK_F7, g_iniPath);
    g_toggleKey = tk > 0 && tk < 256 ? tk : VK_F7;
    for (int i = 0; i < 2; ++i) {
        wchar_t k[16], b[32];
        swprintf_s(k, L"%08X", i == 0 ? kKeyLucia : kKeyJason);
        GetPrivateProfileStringW(L"lock", k, L"", b, 32, g_iniPath);
        if (b[0]) { g_lockVal[i] = static_cast<float>(_wtof(b)); g_lockHas[i] = true; }
    }
}

// Run one queued menu action on the script thread.
//   Karma row:  Left / Right lower / raise by the step.   Step, Mode, Irredeemable: change the value.
//   Jump row:   Left / Right pick a target, Enter goes there.   Lock row: Enter or Left / Right toggles.
static void RunAct(const Act& a) {
    if (a.row == R_MODE) {
        int cur = CurrentMode(), idx = -1;
        for (int i = 0; i < 4; ++i) if (kModeOrder[i] == cur) idx = i;
        int next = idx < 0 ? 0 : (idx + (a.dir < 0 ? 3 : 1)) % 4;
        SetMode(kModeOrder[next]);
        Notify("Karma mode: %s", ModeLabel(kModeOrder[next]));
        return;
    }
    if (a.row == R_STEP) {
        int idx = 2;
        for (int i = 0; i < 4; ++i) if (kSteps[i] == g_step) idx = i;
        g_step = kSteps[(idx + (a.dir < 0 ? 3 : 1)) % 4];
        WriteIniInt(L"menu", L"step", g_step);
        return;
    }
    if (a.row == R_JUMP && !a.pressed) {
        g_jump = (g_jump + (a.dir < 0 ? kJumpCount - 1 : 1)) % kJumpCount;
        return;
    }
    if (a.row == R_KARMA && a.pressed) return; // Enter does nothing on the karma row

    int ci = CharIndex(g_view.key);
    if (!g_view.inGame || ci < 0) { Notify("Karma: load into the game first"); return; }
    void* rec = LookupRecord(g_view.key);
    if (!rec) { Notify("Karma: no record for this character"); return; }

    float cur; uint32_t cond;
    if (!ReadKarma(rec, &cur, &cond)) return;

    float target = cur;
    const char* why = "set";
    if (a.row == R_KARMA) {
        target = cur + (a.dir < 0 ? -(float)g_step : (float)g_step);
        why = a.dir < 0 ? "-step" : "+step";
    } else if (a.row == R_JUMP) { // Enter: go to the picked target
        float v;
        if (!JumpValue(g_jump, ci, &v)) { Notify("Karma: no score at load yet"); return; }
        target = v;
        why = "jump";
    } else if (a.row == R_LOCK) {
        g_lockOn = !g_lockOn;
        if (g_lockOn) { g_lockVal[ci] = cur; g_lockHas[ci] = true; }
        SaveLock();
        Log("lock %s", g_lockOn ? "on" : "off");
        Notify("Karma lock %s", g_lockOn ? "on" : "off");
        return;
    } else if (a.row == R_IRR) {
        uint32_t next = (cond + (a.dir < 0 ? 3 : 1)) % 4;
        if (WriteCondition(rec, next)) {
            Log("%s warnings %u -> %u", CharName(g_view.key), cond, next);
            Notify("Irredeemable: %s", kIrrLabel[next]);
        }
        return;
    }

    if (target < KARMA_MIN) target = KARMA_MIN;
    if (target > KARMA_MAX) target = KARMA_MAX;
    if (cond == 3 && std::fabs(target - cur) >= 0.001f)
        Notify("Irredeemable: karma is frozen. Set it back to none first.");
    RequestKarma(g_view.key, target, why);
    if (g_lockOn) {
        g_lockVal[ci] = target;
        g_lockHas[ci] = true;
        SaveLock();
    }
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------
static void MoveSel(int d) { g_sel = (g_sel + d + R_COUNT) % R_COUNT; }

static void OnKey(DWORD key, WORD repeats, BYTE scanCode, BOOL isExtended, BOOL isWithAlt, BOOL wasDownBefore, BOOL isUpNow) {
    (void)repeats; (void)scanCode; (void)isExtended; (void)isWithAlt;
    if (key == VK_GAMEPAD_RIGHT_SHOULDER) g_rbHeld = !isUpNow;
    if (isUpNow) return;
    bool fresh = !wasDownBefore;

    if (fresh && (key == static_cast<DWORD>(g_toggleKey) || (!g_open && g_rbHeld && key == VK_GAMEPAD_DPAD_DOWN))) {
        g_open = !g_open;
        return;
    }
    if (!g_open) return;

    switch (key) {
        case VK_UP: case VK_NUMPAD8: case VK_GAMEPAD_DPAD_UP:     MoveSel(-1); break;
        case VK_DOWN: case VK_NUMPAD2: case VK_GAMEPAD_DPAD_DOWN: MoveSel(+1); break;
        case VK_LEFT: case VK_NUMPAD4: case VK_GAMEPAD_DPAD_LEFT:   if (fresh) Enqueue(g_sel, -1, false); break;
        case VK_RIGHT: case VK_NUMPAD6: case VK_GAMEPAD_DPAD_RIGHT: if (fresh) Enqueue(g_sel, +1, false); break;
        case VK_RETURN: case VK_NUMPAD5: case VK_GAMEPAD_A:         if (fresh) Enqueue(g_sel, +1, true); break;
        case VK_BACK: case VK_NUMPAD0: case VK_GAMEPAD_B:           if (fresh) g_open = false; break;
        default: break;
    }
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------
static const uint32_t C_BG = 0x07090CBC, C_TEXT = 0xF2F4F7FF, C_DIM = 0x8A93A0FF, C_OK = 0x3FAE5AFF, C_BAD = 0xFF8A80FF;

// A slim panel: header (character, tier, score), a thin meter, then one line per setting.
static void DrawMenu() {
    const float x = 0.020f, w = 0.245f, pad = 0.012f, rowH = 0.031f, ts = 0.019f;
    float y = 0.20f;
    const float total = 0.098f + R_COUNT * rowH + 0.036f;
    drawRect(x, y, w, total, C_BG);

    char line[160];
    if (!g_active) {
        drawText("Karma Control", x + pad, y + 0.012f, 0.019f, C_TEXT, 0);
        drawText("Game code not found in this build.", x + pad, y + 0.040f, 0.016f, C_BAD, 0);
        drawText("See karma_control.log", x + pad, y + 0.062f, 0.015f, C_DIM, 0);
        return;
    }

    uint32_t accent = C_TEXT;
    if (!g_view.inGame) {
        drawText("Karma", x + pad, y + 0.012f, 0.019f, C_TEXT, 0);
        drawText("load into the game", x + pad, y + 0.040f, 0.016f, C_DIM, 0);
    } else {
        float v = g_view.karma;
        bool frozen = g_view.cond == 3;
        const Tier& t = kTiers[TierIndex(v)];
        accent = frozen ? kTiers[0].color : t.color;
        snprintf(line, sizeof(line), "%s%s", CharName(g_view.key), g_lockOn ? "  locked" : "");
        drawText(line, x + pad, y + 0.011f, 0.015f, C_DIM, 0);
        drawText(frozen ? "Irredeemable" : t.name, x + pad, y + 0.030f, 0.021f, accent, 0);
        snprintf(line, sizeof(line), "%d", (int)std::floor(v + 0.5f));
        drawText(line, x + w - pad, y + 0.013f, 0.036f, C_TEXT, 2);

        // Thin meter: one segment per tier, a marker for you.
        const float mx = x + pad, mw = w - 2 * pad, mh = 0.004f, my = y + 0.073f;
        float prev = KARMA_MIN;
        for (int i = 0; i < 4; ++i) {
            float f0 = (prev - KARMA_MIN) / (KARMA_MAX - KARMA_MIN);
            float f1 = (kTiers[i].top - KARMA_MIN) / (KARMA_MAX - KARMA_MIN);
            drawRect(mx + mw * f0, my, mw * (f1 - f0) - 0.002f, mh, (kTiers[i].color & 0xFFFFFF00u) | 0x90u);
            prev = kTiers[i].top;
        }
        float f = (v - KARMA_MIN) / (KARMA_MAX - KARMA_MIN);
        f = f < 0 ? 0 : (f > 1 ? 1 : f);
        drawRect(mx + mw * f - 0.0015f, my - 0.006f, 0.003f, mh + 0.012f, C_TEXT);
    }

    // Rows: label on the left, value on the right, a thin bar marks the selected row.
    int ci = CharIndex(g_view.key);
    float jv = 0;
    bool jok = JumpValue(g_jump, ci, &jv);
    float ry0 = y + 0.098f;
    for (int r = 0; r < R_COUNT; ++r) {
        float ry = ry0 + r * rowH;
        bool sel = (r == g_sel);
        const char* label = "";
        char val[96];
        uint32_t vcol = sel ? C_TEXT : C_DIM;
        val[0] = 0;
        switch (r) {
            case R_KARMA: label = "Karma"; snprintf(val, sizeof(val), "-%d   +%d", g_step, g_step); break;
            case R_STEP:  label = "Step";  snprintf(val, sizeof(val), "%d", g_step); break;
            case R_JUMP:
                label = "Jump to";
                if (jok) snprintf(val, sizeof(val), "%s (%d)", JumpName(g_jump), (int)std::floor(jv + 0.5f));
                else snprintf(val, sizeof(val), "%s", JumpName(g_jump));
                break;
            case R_MODE:  label = "Mode"; snprintf(val, sizeof(val), "%s", ModeShort(CurrentMode())); break;
            case R_LOCK:
                label = "Lock";
                snprintf(val, sizeof(val), "%s", g_lockOn ? "on" : "off");
                if (g_lockOn) vcol = C_OK;
                break;
            default:
                label = "Irredeemable";
                snprintf(val, sizeof(val), "%s", kIrrLabel[g_view.cond < 4 ? g_view.cond : 0]);
                if (g_view.cond == 3) vcol = C_BAD;
                break;
        }
        if (sel) drawRect(x, ry + 0.004f, 0.003f, rowH - 0.008f, accent);
        drawText(label, x + pad, ry + 0.006f, ts, sel ? C_TEXT : C_DIM, 0);
        if (sel) { // arrows on the selected row show it can be changed
            char sv[110];
            snprintf(sv, sizeof(sv), "< %s >", val);
            drawText(sv, x + w - pad, ry + 0.006f, ts, vcol, 2);
        } else {
            drawText(val, x + w - pad, ry + 0.006f, ts, vcol, 2);
        }
    }
    drawText("Up/Down   Left/Right   Enter", x + pad, ry0 + R_COUNT * rowH + 0.008f, 0.013f, C_DIM, 0);
}

// ---------------------------------------------------------------------------
// Script
// ---------------------------------------------------------------------------
static void Init() {
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    Log("ViceHook %06X, game version stamp %u, image at %p", getHookVersion(), getGameVersion(), (void*)g_base);
    if (!g_base) { Log("!! no game image, mod inactive"); return; }
    LoadIni(true);
    LoadMenuSettings();

    // The set-condition body contains "call rva 0x1B36C20": matching it proves the record lookup.
    g_lookupOk = BytesMatch(g_base + kSetConditionRva, kSetConditionBody, sizeof(kSetConditionBody));
    if (!g_lookupOk) Log("!! set_condition body differs: record lookup not verified, menu changes disabled");
    InstallApplyHook();
    g_active = g_applyHooked && g_lookupOk;
    if (!g_active) Log("!! karma code not found / differs (different game build?), mod inactive");
    if (!nativeExists(kNativeGetPlayerCharacterHash)) Log("!! VI_GET_PLAYER_CHARACTER_HASH native not found in this game");
}

static void ScriptMain() {
    Init();
    ULONGLONG lastIni = 0, lastRead = 0, lastLock = 0;
    uintptr_t lastConfig = 0;

    for (;;) {
        ULONGLONG now = GetTickCount64();

        if (now - lastIni >= 1000) {
            lastIni = now;
            LoadIni(false);
            if (g_active && g_debug) { // dump the event table again when a new save builds a new config
                uintptr_t manager = 0, config = 0;
                if (ReadU64(g_base + kManagerGlobal, &manager) && manager && ReadU64(manager + 0x140, &config) &&
                    config && config != lastConfig) {
                    Log("manager=%p config=%p", (void*)manager, (void*)config);
                    DumpTables(config);
                    lastConfig = config;
                }
            }
        }

        if (g_active && (g_open || g_queueN || now - lastRead >= 250)) {
            lastRead = now;
            View v;
            uint32_t key = CurrentKey();
            void* rec = key ? LookupRecord(key) : nullptr;
            if (rec && ReadKarma(rec, &v.karma, &v.cond)) {
                v.inGame = true;
                v.key = key;
                int ci = CharIndex(key);
                if (ci >= 0 && !g_originalHas[ci]) {
                    g_original[ci] = v.karma;
                    g_originalHas[ci] = true;
                    Log("%s score at load: %.2f", CharName(key), (double)v.karma);
                }
            }
            g_view = v;
        }

        // Menu actions queued by the key handler.
        if (g_queueN) {
            Act local[32];
            int n = g_queueN;
            memcpy(local, g_queue, sizeof(Act) * n);
            g_queueN = 0;
            for (int i = 0; i < n; ++i) RunAct(local[i]);
            // Re-read so the menu shows the result this frame.
            void* rec = g_view.inGame ? LookupRecord(g_view.key) : nullptr;
            if (rec) ReadKarma(rec, &g_view.karma, &g_view.cond);
        }

        // Lock: pull karma back to the locked value once a second.
        if (g_active && g_lockOn && g_view.inGame && now - lastLock >= 1000) {
            lastLock = now;
            int ci = CharIndex(g_view.key);
            if (ci >= 0) {
                if (!g_lockHas[ci]) { g_lockVal[ci] = g_view.karma; g_lockHas[ci] = true; SaveLock(); }
                else if (std::fabs(g_lockVal[ci] - g_view.karma) > 0.01f) RequestKarma(g_view.key, g_lockVal[ci], "lock");
            }
        }

        if (g_open) {
            blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
            DrawMenu();
        }
        WAIT(0);
    }
}

// ---------------------------------------------------------------------------
BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(mod);
        g_module = mod;
        InitializeCriticalSection(&g_logLock);

        // karma.ini and the log go next to ViceHook.dll: ViceHook loads plugins from copies, so the
        // plugin's own folder may not be stable. Fall back to the plugin's folder.
        wchar_t dir[MAX_PATH];
        DWORD n = 0;
        HMODULE hv = GetModuleHandleW(L"ViceHook.dll");
        if (hv) n = GetModuleFileNameW(hv, dir, MAX_PATH);
        if (!n) n = GetModuleFileNameW(mod, dir, MAX_PATH);
        while (n && dir[n - 1] != L'\\') --n;
        dir[n] = 0;
        wcscpy_s(g_iniPath, dir);
        wcscat_s(g_iniPath, L"karma.ini");
        wchar_t logPath[MAX_PATH];
        wcscpy_s(logPath, dir);
        wcscat_s(logPath, L"karma_control.log");
        _wfopen_s(&g_log, logPath, L"w");
        Log("karma_control (ViceHook) loaded");

        keyboardHandlerRegister(&OnKey);
        scriptRegister(mod, &ScriptMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        if (!reserved) { // unloaded (hot reload), not process exit
            keyboardHandlerUnregister(&OnKey);
            scriptUnregister(mod);
            RemoveApplyHook();
        }
    }
    return TRUE;
}