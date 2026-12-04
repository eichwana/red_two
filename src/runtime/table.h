// Tables emitted by the recompiler (gen/<release>/table.cpp), one set per release of the game
// built into the program (USA GSWE64, Europe GSWP64, Japan GSWJ13).
#pragma once
#include "ctx.h"

namespace rt {

struct FuncEntry {
    u32 addr;
    GuestFn fn;
};
struct SymName {
    u32 addr;
    const char* name;
};
struct HleOrig {  // a hooked function's own body, by the hook's name
    const char* name;
    GuestFn fn;
};
struct AddrPair {  // a USA address and the same thing in this release
    u32 usa, here;
};
struct CodeRange {
    u32 start, end;
};

struct RegionCode {
    const char* id;               // "GSWE64"
    const FuncEntry* funcs;
    u32 funcCount;
    const SymName* names;         // {0, nullptr}-terminated
    const FuncEntry* orig;        // translated bodies of hooked functions, {0, nullptr}-terminated
    const HleOrig* hleOrig;       // {nullptr, nullptr}-terminated
    const AddrPair* addrMap;      // sorted by USA address; empty for the USA release
    u32 addrCount;
    const CodeRange* code;        // the game's code sections, {0, 0}-terminated
};

// Every release built into this program ({nullptr}-terminated; gen/regions.cpp, CMake)
extern const RegionCode* const g_regions[];
// The release being run (selectRegion, before the game boots); nullptr before
extern const RegionCode* g_region;

}  // namespace rt
