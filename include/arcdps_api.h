#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// arcdps_api.h  –  Minimal arcdps unofficial plugin API
//
// Based on the public arcdps SDK documentation:
//   https://www.deltaconnected.com/arcdps/api/README.txt
//
// TWO-STAGE INITIALISATION (current API):
//
//   arcdps calls get_init_addr(arcver, imguictx, ...) once after loading.
//   That function must:
//     1. Call ImGui::SetCurrentContext(imguicontext)
//     2. Return a FUNCTION POINTER -- arcdps_exports* (__cdecl*)()
//   arcdps then calls the returned function (no args) to get the exports table.
//
//   For unload, get_release_addr(reason) likewise returns a void (__cdecl*)()
//   that arcdps calls to perform cleanup.
// ─────────────────────────────────────────────────────────────────────────────

#include <cstdint>
#include <windows.h>

// Forward-declare ImGuiContext so we don't need imgui.h here.
struct ImGuiContext;

// ── Combat event ─────────────────────────────────────────────────────────────

struct cbtevent {
    uint64_t time;                // server unix timestamp in ms
    uint64_t src_agent;           // unique agent id (ptr-sized)
    uint64_t dst_agent;
    int32_t  value;               // damage / heal value
    int32_t  buff_dmg;            // estimated buff/condition damage
    uint32_t overstack_value;     // overkill / overheal amount
    uint32_t skillid;             // GW2 skill id
    uint16_t src_instid;          // volatile in-instance id for source
    uint16_t dst_instid;
    uint16_t src_master_instid;   // master instid (minions/pets)
    uint16_t dst_master_instid;
    uint8_t  iff;                 // IFF enum (friend/foe/unknown)
    uint8_t  buff;                // 1 = buff/condition event; 0 = physical
    uint8_t  result;              // Result enum
    uint8_t  is_activation;       // ActivationType enum
    uint8_t  is_buffremove;       // BuffRemove enum
    uint8_t  is_ninety;           // source was above 90% hp
    uint8_t  is_fifty;            // target was below 50% hp
    uint8_t  is_moving;           // source was moving
    uint8_t  is_statechange;      // StateChange enum; non-zero = state event
    uint8_t  is_flanking;         // hit from flank
    uint8_t  is_shields;          // target had shields
    uint8_t  is_offcycle;         // buff was off-cycle tick
    uint8_t  pad61;
    uint8_t  pad62;
    uint8_t  pad63;
    uint8_t  pad64;
};

// ── Agent descriptor ─────────────────────────────────────────────────────────

struct ag {
    const char* name;      // agent name (null-terminated, may be nullptr)
    uintptr_t   id;        // agent id (matches cbtevent src/dst_agent)
    uint32_t    prof;      // GW2 profession id
    uint32_t    elite;     // GW2 elite spec id (0 = core)
    uint32_t    self;      // 1 if this is the local player
    uint16_t    team;      // team id
};

// ── Enumerations ─────────────────────────────────────────────────────────────

enum IFF : uint8_t {
    IFF_FRIEND  = 0,
    IFF_FOE     = 1,
    IFF_UNKNOWN = 2,
};

enum StateChange : uint8_t {
    STATECHANGE_NONE              =  0,
    STATECHANGE_ENTERCOMBAT       =  1,  // value = subgroup
    STATECHANGE_EXITCOMBAT        =  2,
    STATECHANGE_CHANGEUP          =  3,
    STATECHANGE_CHANGEDEAD        =  4,
    STATECHANGE_CHANGEDOWN        =  5,
    STATECHANGE_SPAWN             =  6,
    STATECHANGE_DESPAWN           =  7,
    STATECHANGE_HEALTHUPDATE      =  8,  // value = hp% * 10000
    STATECHANGE_LOGSTART          =  9,  // value = server unix ms
    STATECHANGE_LOGEND            = 10,
    STATECHANGE_WEAPSWAP          = 11,
    STATECHANGE_MAXHEALTHUPDATE   = 12,  // value = max hp
    STATECHANGE_POINTOFVIEW       = 13,  // src_agent = local player agent id
    STATECHANGE_LANGUAGE          = 14,
    STATECHANGE_GWBUILD           = 15,
    STATECHANGE_SHARDID           = 16,
    STATECHANGE_REWARD            = 17,
    STATECHANGE_BUFFINITIAL       = 18,
    STATECHANGE_POSITION          = 19,
    STATECHANGE_VELOCITY          = 20,
    STATECHANGE_FACING            = 21,
    STATECHANGE_TEAMCHANGE        = 22,
    STATECHANGE_ATTACKTARGET      = 23,
    STATECHANGE_TARGETABLE        = 24,
    STATECHANGE_MAPID             = 25,
    STATECHANGE_REPLINFO          = 26,
    STATECHANGE_STACKACTIVE       = 27,
    STATECHANGE_STACKRESET        = 28,
    STATECHANGE_GUILD             = 29,
    STATECHANGE_BUFFINFO          = 30,
    STATECHANGE_BUFFFORMULA       = 31,
    STATECHANGE_SKILLINFO         = 32,
    STATECHANGE_SKILLLIST         = 33,
    STATECHANGE_NETWORKID         = 34,
    STATECHANGE_TICKRATE          = 35,
    STATECHANGE_LAST90BEFOREDOWN  = 36,
    STATECHANGE_EFFECT            = 37,
    STATECHANGE_IDTOGUID          = 38,
    STATECHANGE_LOGNPCUPDATE      = 39,
    STATECHANGE_IDLERESOURCE      = 40,
    STATECHANGE_GLIDER            = 41,
    STATECHANGE_STUNBREAK         = 42,
    STATECHANGE_DEBUGLINE         = 43,
    STATECHANGE_FRACTALSCALE      = 45,
    STATECHANGE_BREAKBARSTATE     = 47,
    STATECHANGE_BREAKBARPERCENT   = 48,
    STATECHANGE_BARRIERUPDATE     = 51,  // value = barrier% * 10000
    STATECHANGE_STATRESET         = 52,
    STATECHANGE_EXTENSION         = 53,
    STATECHANGE_LAST              = 57,
};

enum Result : uint8_t {
    RESULT_NORMAL       = 0,
    RESULT_CRIT         = 1,
    RESULT_GLANCE       = 2,
    RESULT_BLOCK        = 3,
    RESULT_EVADE        = 4,
    RESULT_INTERRUPT    = 5,
    RESULT_ABSORB       = 6,
    RESULT_BLIND        = 7,
    RESULT_KILLINGBLOW  = 8,
    RESULT_DOWNED       = 9,
    RESULT_BREAKBAR     = 10,
    RESULT_ACTIVATION   = 11,
};

enum ActivationType : uint8_t {
    ACTIVATION_NONE              = 0,
    ACTIVATION_NORMAL            = 1,
    ACTIVATION_QUICKNESS         = 2,
    ACTIVATION_CANCELLED_FIRE    = 3,
    ACTIVATION_CANCELLED_NOTFIRE = 4,
    ACTIVATION_RESET             = 5,
};

enum BuffRemove : uint8_t {
    BUFFREMOVE_NONE   = 0,
    BUFFREMOVE_ALL    = 1,
    BUFFREMOVE_SINGLE = 2,
    BUFFREMOVE_MANUAL = 3,
};

// ── Callback typedefs ─────────────────────────────────────────────────────────
//
// All event/render callbacks return void.
// wnd_nofilter/wnd_filter return UINT (the possibly-modified window message).

using fn_wnd    = UINT(__cdecl*)(HWND, UINT, WPARAM, LPARAM);
// imgui(not_charsel_or_loading, hide_if_combat_or_ooc)
using fn_imgui  = void(__cdecl*)(uint32_t, uint32_t);
using fn_combat = void(__cdecl*)(cbtevent*, ag*, ag*, const char*, uint64_t, uint64_t);
using fn_opts   = void(__cdecl*)();
using fn_optwin = void(__cdecl*)(char*);

// ── arcdps exports table ──────────────────────────────────────────────────────
//
// Returned by the mod_init function that get_init_addr points arcdps to.
// arcdps COPIES this struct after mod_init returns; the original pointer need
// not stay valid beyond that call.
//
// size  MUST equal sizeof(arcdps_exports).
// sig   MUST be a unique non-zero 32-bit value.  Set to 0 (and size to a char*
//       error message) to signal a load error.

struct arcdps_exports {
    uint64_t     size;           // MUST = sizeof(arcdps_exports)
    uint32_t     sig;            // unique 32-bit plugin signature (non-zero)
    uint32_t     imguivers;      // IMGUI_VERSION_NUM from the imgui.h you built against
    const char*  out_name;       // display name shown in arcdps UI
    const char*  out_build;      // build / version string
    fn_wnd       wnd_nofilter;   // WndProc, before arcdps input filtering
    fn_combat    combat;         // area combat events (whole squad + nearby)
    fn_imgui     imgui;          // called every frame before ImGui::Render
    fn_opts      options_tab;    // called when drawing the module's options tab
    fn_combat    combat_local;   // local combat events (player + pets only)
    fn_wnd       wnd_filter;     // WndProc, after arcdps input filtering
    fn_optwin    options_windows;// called during options window list, before checkbox
};

// ── DLL exports ──────────────────────────────────────────────────────────────
//
// get_init_addr  –  arcdps calls this once after loading the DLL.
//   Must call ImGui::SetCurrentContext(imguicontext), then return a
//   function pointer:  arcdps_exports* (__cdecl*)()
//   arcdps calls that function (no args) to receive the exports table.
//
// get_release_addr  –  arcdps calls this when unloading.
//   Must return a function pointer:  void (__cdecl*)()
//   arcdps calls that function (no args) for cleanup.
//   Returning nullptr triggers a warning but does not prevent unload.

extern "C" __declspec(dllexport)
void* __cdecl get_init_addr(
    char*         arcdps_version, // arcdps build date string
    void*         imguicontext,   // pass to ImGui::SetCurrentContext
    void*         id3dptr,        // active IDXGISwapChain* or IDirect3DDevice9*
    HANDLE        arcdll,         // HMODULE of arcdps.dll (for GetProcAddress extras)
    void*         mallocfn,       // arcdps malloc (for ImGui::SetAllocatorFunctions)
    void*         freefn,         // arcdps free   (for ImGui::SetAllocatorFunctions)
    uint32_t      imguiversion    // IMGUI_VERSION_NUM arcdps was built against
);

extern "C" __declspec(dllexport)
void* __cdecl get_release_addr(uint32_t reason);

// ── Utility exports from arcdps.dll (via GetProcAddress on arcdll) ───────────
//
//  "e0"   wchar_t* e0()                     path to arcdps ini file
//  "e3"   void e3(char* str)                log to arcdps.log
//  "e5"   void e5(ImVec4** out)             write colour array ptrs (out[0..4])
//  "e6"   uint64_t e6()                     bitmask of current UI settings
//  "e7"   uint64_t e7()                     modifier virtual key ids
//  "e8"   void e8(char* str)                log to logger window, extension tab
//  "e9"   void e9(cbtevent* ev, uint32_t sig)   inject event into ring buffer
//  "e10"  void e10(cbtevent* ev, uint32_t sig)  inject event with skill processing
