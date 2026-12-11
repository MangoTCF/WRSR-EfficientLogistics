// Efficient Logistics - construction office trucks deliver to several sites in
// one trip; road distribution office (supply base) trucks to several
// destinations (the logistics part below).
//
// Each office tick builds a list of jobs, one per site and resource
// (FUN_14014eb10: the site's need = required - delivered - in transit), picks
// a truck for each and hands it over in FUN_140169440 (the dispatch): the
// schedule becomes source -> site -> office and the load at the source is
// what that one site still needs (stop record 0, +4: fraction of the truck's
// capacity). A 20 t truck carrying 5 t, then 2 t, then 10 t makes three trips.
//
// The plugin lets the game dispatch as before, then adds up to
// max_extra_sites more sites of the same office that need the same resource,
// nearest first, between the site and the office, and raises the load to
// their sum. The game's unloading already stops at what a site needs (+1 t),
// so the rest stays on the truck for the next site.
//
// Cargo in transit is counted per truck by FUN_14016cad0: a site anywhere
// ahead in its schedule gets the truck's whole planned load. With several
// sites on board that would reserve the full load at each of them, so its
// one call is redirected and answered from the plugin's plan for the truck.
//
// What is left on board after the last site (the margin, or a site that
// took less) is thrown away with the game's own "discard cargo" once the truck
// is past that site, so it comes back empty and free for any job.
//
// Addresses, formulas and the reasoning: docs/findings.md.

#include "../include/tesmio_plugin.h"
#include <algorithm>
#include <cstdint>
#include <math.h>
#include <unordered_map>

#define CL_VERSION "1.3.1"
#define CL_INI     "plugins\\efficientlogistics_tesmio.ini"

// ---------------------------------------------------------------- signatures (1.2.0.9)
static const short SIG_DISPATCH[] = {       // FUN_140169440(world, job*, office) -> char
    0x48,0x8b,0xc4, 0x41,0x56, 0x48,0x81,0xec,0x80,0x00,0x00,0x00, 0x48,0xc7,0x40,0xa8,0xfe,0xff,0xff,0xff,
    0x48,0x89,0x58,0x08, 0x48,0x89,0x68,0x10, 0x48,0x89,0x70,0x18,
};
static const short SIG_TRANSIT[] = {        // FUN_14016cad0(world, resource, truck, site, char) -> float
    0x48,0x89,0x5c,0x24,0x10, 0x56, 0x48,0x83,0xec,0x20, 0x49,0x8b,0xd9, 0x4d,0x8b,0xd0, 0x4c,0x8b,0xda,
    0x48,0x8b,0xf1, 0x0f,0x57,0xc0, 0x48,0x85,0xd2,
};
static const short SIG_NEED[] = {           // FUN_14016cdd0(world, site, resource, char, float*) -> float
    0x48,0x89,0x5c,0x24,0x08, 0x48,0x89,0x6c,0x24,0x10, 0x48,0x89,0x74,0x24,0x18, 0x48,0x89,0x7c,0x24,0x20,
    0x41,0x56, 0x48,0x83,0xec,0x30, 0x48,0x8b,0x74,0x24,0x60,
};
static const short SIG_CAPACITY[] = {       // FUN_1406f1e00(truck, resource, char full, char) -> float
    0x48,0x89,0x5c,0x24,0x18, 0x48,0x89,0x74,0x24,0x20, 0x57, 0x41,0x54, 0x41,0x56,
    0x48,0x3b,0x15,-1,-1,-1,-1, 0x4c,0x8b,0xd2, 0x4c,0x8b,0x99,0x48,0x17,0x00,0x00,
};
static const short SIG_INSERT_STOP[] = {    // FUN_1406afac0(truck, building, after, raw) -> char
    0x48,0x89,0x54,0x24,0x10, 0x55, 0x56, 0x57, 0x41,0x54, 0x41,0x55, 0x41,0x56, 0x41,0x57,
    0x48,0x81,0xec,0xe0,0x01,0x00,0x00, 0x48,0xc7,0x44,0x24,0x30,0xfe,0xff,0xff,0xff,
    0x48,0x89,0x9c,0x24,0x30,0x02,0x00,0x00,
};
static const short SIG_DISCARD[] = {        // FUN_1406f2f30(vehicle, char) - the "discard cargo" button
    0x40,0x57, 0x41,0x57, 0x48,0x83,0xec,0x38, 0x48,0x8b,0x81,0xa8,0x03,0x00,0x00, 0x45,0x33,0xff,
    0x48,0x2b,0x81,0xa0,0x03,0x00,0x00,
};
// logistics
static const short SIG_LOG_DISPATCH[] = {   // FUN_140200000(world, truck, office) -> bool
    0x4c,0x8b,0xdc, 0x53, 0x55, 0x56, 0x57, 0x41,0x55, 0x48,0x83,0xec,0x70, 0x49,0x8d,0x98,0x58,0x0d,0x00,0x00,
    0x45,0x0f,0x29,0x43,0xa8, 0x48,0x8b,0x43,0x08, 0x49,0x8b,0xe8,
};
static const short SIG_ACCEPT[] = {         // FUN_1401f8c20(world, job, truck, office) -> bool
    0x40,0x55, 0x56, 0x41,0x55, 0x41,0x56, 0x48,0x83,0xec,0x78,
    0x4d,0x8b,0x99,0x38,0x0d,0x00,0x00, 0x45,0x32,0xed, 0x48,0x63,0x42,0x18,
};
static const short SIG_JOB_UPDATE[] = {     // FUN_1401ff690(world, office, job)
    0x48,0x85,0xd2, 0x0f,0x84,0xa0,0x00,0x00,0x00, 0x48,0x89,0x5c,0x24,0x10, 0x48,0x89,0x6c,0x24,0x18, 0x57,
    0x48,0x83,0xec,0x20, 0x49,0x8b,0xf8, 0x48,0x8b,0xda,
};
// The two wrappers of FUN_14044dd60 the per-tick rebuild calls (r8b = 1 / 0).
static const short SIG_REGISTER_A[] = {
    0x48,0x85,0xd2, 0x74,0x1d, 0x48,0x8b,0x82,0x48,0x17,0x00,0x00, 0x48,0x85,0xc0, 0x74,0x09,
    0x83,0xb8,0xb8,0x02,0x00,0x00,0x04, 0x74,0x08, 0x41,0xb0,0x01, 0xe9,
};
static const short SIG_REGISTER_B[] = {
    0x48,0x85,0xd2, 0x74,0x1d, 0x48,0x8b,0x82,0x48,0x17,0x00,0x00, 0x48,0x85,0xc0, 0x74,0x09,
    0x83,0xb8,0xb8,0x02,0x00,0x00,0x04, 0x74,0x08, 0x45,0x33,0xc0, 0xe9,
};
static const short SIG_COPY_SETTINGS[] = {  // FUN_1401fba40(half record, settings)
    0x48,0x89,0x5c,0x24,0x08, 0x57, 0x48,0x83,0xec,0x20, 0x0f,0xb6,0x02, 0x48,0x8b,0xda, 0x88,0x01, 0x48,0x8b,0xf9,
    0x8b,0x42,0x04, 0x48,0x83,0xc2,0x08, 0x89,0x41,0x04, 0x48,0x83,0xc1,0x08, 0xe8,-1,-1,-1,-1,
};
#define LOG_DISPATCH_CALLS 2
#define REGISTER_CALLS     1        // each, in the rebuild FUN_1401523b0

#define DISPATCH_CALLS 3            // 2 in the office tick, 1 elsewhere
#define TRANSIT_CALLS  1            // FUN_140154090, the in-transit sum

#define SIG(x) x, sizeof(x) / sizeof(x[0])

// ---------------------------------------------------------------- game layout
// world
#define W_WORKERS    0xC368  // resource*: workers
#define W_SPECIAL    0xC458  // resource* the reservations count as another one
// office job (0x40 bytes, FUN_14014eb10)
#define J_SITE       0x00
#define J_SOURCE     0x08
#define J_TRUCK      0x10
#define J_RESOURCE   0x20
#define J_NO_RETURN  0x28    // int: 0 = the office is the last stop
#define J_LOAD       0x30    // float: load fraction for stop 0
#define J_NEED       0x34    // float: what the site still needs
// vehicle
#define V_CARGO      0x3B8   // vector of 16-byte {resource*, float amount, float}
#define V_RECORDS    0x638   // vector of 0x198-byte stop settings, one per stop
#define V_STOPS      0x680   // vector of building*
#define V_STOP_INDEX 0x698   // int: the stop it is going to / at
#define V_IN         0x4F0   // building*: the one it is in
#define V_OFFICE     0x4F8   // building*: its workplace
#define V_SERVICE    0x528   // building*: current loading/unloading target
#define V_LOADED     0x560   // float: capacity fraction loaded at this stop
#define V_TRANSFER_PHASE 0x594  // int: 0 unloading, 1 loading, 2 transfer complete
#define V_IDLE_TIME  0x598   // float: elapsed time without a transfer
#define V_TYPE       0x1748
// distribution office job (0x80 bytes, office+0xD58)
#define LJ_RESOURCE  0x00
#define LJ_SOURCE    0x10
#define LJ_SOURCE_LINK 0x18  // int: index of the loading link
#define LJ_AVAILABLE 0x30   // double: stock less outbound reservations
#define LJ_STOCK_CAP 0x38   // double: source storage capacity
#define LJ_DEST      0x48
#define LJ_FILLED    0x68    // double: what the destination holds + has coming
#define LJ_ROOM      0x70    // double: what it may hold
// vehicle type
#define T_CLASS      0x8650  // int: cargo class (7 = passengers, 0x11 drums, 0x12 = machines)
#define T_CAPACITY   0x8654  // float
// resource: float unit per cargo class at +0xCC + class * 0x20
#define R_UNIT       0xCC
// stop settings (0x198 bytes)
#define REC_SIZE     0x198
#define REC_LOAD_ON  0x00    // u8: load here
#define REC_LOAD     0x04    // float: load up to this fraction of the capacity
#define REC_FILTER   0x08    // vector of 16-byte {resource*, ...}: what is loaded here
#define REC_LOAD_WAIT 0x28
#define REC_UNLOAD_ON 0xC8   // u8: unload here
#define REC_UNLOAD   0xCC    // float
#define REC_UNLOAD_FILTER 0xD0
// building
#define B_POSITION   0x3A0   // float3: its C3D_NODE (+0x320) position (+0x80)
#define B_OFFICE_SITES 0xF90 // construction office: vector of site*
#define B_JOBS       0xD58   // distribution office: vector of 0x80-byte jobs
#define B_LINKS      0xD38   // distribution office: vector of link*, link+0x10 -> stop settings (2 x 0xC8 + ...)
#define B_RESERVED_A 0x9B8   // vector of {resource*, float}: in transit, rebuilt every tick
#define B_RESERVED_B 0x9D0

typedef char  (*FnDispatch)(BYTE* world, BYTE* job, BYTE* office);
typedef float (*FnTransit)(BYTE* world, BYTE* res, BYTE* truck, BYTE* site, char flag);
typedef float (*FnNeed)(BYTE* world, BYTE* site, BYTE* res, char lessTransit, float* transit);
typedef float (*FnCapacity)(BYTE* truck, BYTE* res, char full, char any);
typedef char  (*FnInsertStop)(BYTE* truck, BYTE* building, int after, char raw);
typedef void  (*FnDiscard)(BYTE* vehicle, char keep);

static FnDispatch   g_dispatch;
static FnTransit    g_transit;
static FnNeed       g_need;
static FnCapacity   g_capacity;
static FnInsertStop g_insertStop;
static FnDiscard    g_discard;

// ---------------------------------------------------------------- settings
static struct {
    int   maxExtra;         // sites added to one trip
    float maxDistance;      // m from the first site, 0 = any
    float minExtra;         // t: smaller rests are not worth a stop
    float margin;           // t loaded on top: the last site takes it (it accepts its need + 1 t)
    int   clearRest;        // throw away what is left after the last site
    int   traceOthers;      // log the stops other vehicles get (research)
    int   logistics;        // distribution office trips too
    int   mixedCargo;       // combine compatible resources from one pickup
    int   log;
} cfg;

// ---------------------------------------------------------------- reading
template <class T> static T Get(const BYTE* p, size_t off) { T v; memcpy(&v, p + off, sizeof(T)); return v; }
template <class T> static void Set(BYTE* p, size_t off, T v) { memcpy(p + off, &v, sizeof(T)); }

static BYTE* Ptr(const BYTE* p, size_t off) { return Get<BYTE*>(p, off); }

// A game vector at p + off: begin, end.
static size_t Count(const BYTE* p, size_t off, size_t stride)
{
    BYTE* b = Ptr(p, off);
    BYTE* e = Ptr(p, off + 8);
    return b && e > b ? (size_t)(e - b) / stride : 0;
}

static BYTE* Item(const BYTE* p, size_t off, size_t stride, size_t i) { return Ptr(p, off) + i * stride; }

static BYTE* Stop(const BYTE* truck, size_t i) { return Ptr(Item(truck, V_STOPS, 8, i), 0); }

static BYTE* Record(const BYTE* truck, size_t i) { return Item(truck, V_RECORDS, REC_SIZE, i); }

static float Distance(const BYTE* a, const BYTE* b)
{
    float dx = Get<float>(a, B_POSITION) - Get<float>(b, B_POSITION);
    float dz = Get<float>(a, B_POSITION + 8) - Get<float>(b, B_POSITION + 8);
    return sqrtf(dx * dx + dz * dz);
}

static float CargoTotal(const BYTE* truck)
{
    float t = 0.0f;
    for (size_t i = 0, n = Count(truck, V_CARGO, 16); i < n; ++i) t += Get<float>(Item(truck, V_CARGO, 16, i), 8);
    return t;
}

// ---------------------------------------------------------------- plans
// The plugin's own record of a multi-site trip: which stop gets how much.
#define MAX_EXTRA 8
struct PlanStop { BYTE* site; int index; float amount; };
struct Plan {
    BYTE*    res;
    BYTE*    source;
    int      n;
    PlanStop s[1 + MAX_EXTRA];
};

static std::unordered_map<BYTE*, Plan> g_plans;     // by truck, under g_lock
static bool ExtendConstructionMixed(BYTE* world, BYTE* truck, BYTE* office, BYTE* primary, float load);
static BYTE* ConstructionManifest(const BYTE* truck);
static void ClearReturnedConstruction(BYTE* truck);
static float ConstructionTransit(const BYTE* truck, const BYTE* site, const BYTE* resource);

// The truck still runs the trip the plan describes.
static bool PlanValid(const BYTE* truck, const Plan& p)
{
    size_t n = Count(truck, V_STOPS, 8);
    if (n < 2 || Stop(truck, 0) != p.source) return false;
    for (int i = 0; i < p.n; ++i)
        if ((size_t)p.s[i].index >= n || Stop(truck, p.s[i].index) != p.s[i].site) return false;
    return true;
}

// ---------------------------------------------------------------- hooks
// The trip is over: past its last site, or the schedule was changed and the
// truck is on its way back to (or in) its office. What is left on board then
// goes - otherwise the truck waits in the office with it until a job for
// that resource comes up.
static bool Finished(BYTE* truck, const Plan& p)
{
    int at = Get<int>(truck, V_STOP_INDEX);
    bool valid = PlanValid(truck, p);
    bool over;
    if (valid) over = at > p.s[p.n - 1].index;
    else {
        BYTE* office = Ptr(truck, V_OFFICE);
        size_t n = Count(truck, V_STOPS, 8);
        over = office && (Ptr(truck, V_IN) == office || (at >= 0 && (size_t)at < n && Stop(truck, at) == office));
        if (!over && cfg.log) Logf("EfficientLogistics  truck %p: schedule changed, its plan is dropped", truck);
        if (!over) return true;                           // dropped, nothing thrown away
    }
    if (!over) return false;
    float left = CargoTotal(truck);
    if (cfg.clearRest && left > 0.0f) {
        g_discard(truck, 0);
        if (cfg.log) Logf("EfficientLogistics  truck %p: trip done, %.2f left on board thrown away", truck, left);
    }
    return true;
}

// FUN_14016cad0: what this truck brings to site. The game finds the site's
// first stop from the current one on: ahead -> the whole planned load, at it
// -> what is on board. With a plan: ahead -> the site's share, at it -> no
// more than the share.
static float HookTransit(BYTE* world, BYTE* res, BYTE* truck, BYTE* site, char flag)
{
    if (truck && site && !flag && ConstructionManifest(truck)) {
        ClearReturnedConstruction(truck);
        return ConstructionTransit(truck, site, res);
    }
    float game = g_transit(world, res, truck, site, flag);
    if (!truck || !site || flag) return game;
    EnterCriticalSection(&g_lock);
    float r = game;
    auto it = g_plans.find(truck);
    if (it != g_plans.end() && Finished(truck, it->second)) {
        g_plans.erase(it);
    }
    else if (it != g_plans.end()) {
        if (it->second.res == res) {
            const Plan& p = it->second;
            int at = Get<int>(truck, V_STOP_INDEX);
            if (at < 0) at = 0;
            int k = -1;
            for (size_t i = at, n = Count(truck, V_STOPS, 8); i < n; ++i)
                if (Stop(truck, i) == site) { k = (int)i; break; }
            for (int i = 0; i < p.n; ++i) {
                if (p.s[i].index != k) continue;
                if (at < k) r = p.s[i].amount;
                else if (game > p.s[i].amount) r = p.s[i].amount;
                break;
            }
        }
    }
    LeaveCriticalSection(&g_lock);
    return r;
}

struct Candidate { BYTE* site; float need; };

// A one-site trip is remembered too, so its rest goes after the site.
static void Remember(BYTE* truck, BYTE* res, BYTE* source, BYTE* site, float amount)
{
    Plan plan = {};
    plan.res = res; plan.source = source;
    plan.s[plan.n++] = { site, 1, amount };
    EnterCriticalSection(&g_lock);
    g_plans[truck] = plan;
    LeaveCriticalSection(&g_lock);
}

// Load amount t plus the margin, as a fraction of the capacity. Without the
// margin a few hundredths of a tonne go missing on the way and the office
// sends a truck again for 0.03 t.
static void SetLoad(BYTE* truck, float amount, float cap)
{
    float load = (amount + cfg.margin) / cap;
    if (load > 1.0f) load = 1.0f;
    Set<float>(Record(truck, 0), REC_LOAD, load);
}

// After the game gave the truck source -> site -> office: more sites on the way.
static const char* Extend(BYTE* world, BYTE* job, BYTE* office)
{
    BYTE* truck  = Ptr(job, J_TRUCK);
    BYTE* first  = Ptr(job, J_SITE);
    BYTE* source = Ptr(job, J_SOURCE);
    BYTE* res    = Ptr(job, J_RESOURCE);
    if (!truck || !first || !res) return "not a delivery";
    if (!source) return "no source";
    if (Get<int>(job, J_NO_RETURN) != 0) return "no return to the office";
    if (res == Ptr(world, W_WORKERS)) return "workers";
    BYTE* type = Ptr(truck, V_TYPE);
    if (!type) return "no vehicle type";
    int cls = Get<int>(type, T_CLASS);
    if (cls == 7 || cls == 0x12) return "not a cargo vehicle";
    if (Count(truck, V_STOPS, 8) != 3 || Count(truck, V_RECORDS, REC_SIZE) != 3) return "not 3 stops";
    if (Stop(truck, 0) != source || Stop(truck, 1) != first || Stop(truck, 2) != office) return "not source-site-office";

    float cap = g_capacity(truck, res, 1, 0);
    if (!(cap > 0.0f)) return "no capacity";
    float load = Get<float>(Record(truck, 0), REC_LOAD);
    if (load >= 0.999f) return "already full";
    float firstNeed = load * cap;
    // The margin stays free even when the sites could fill the truck: a full
    // truck delivers a few hundredths less than loaded, and a share planned
    // to the last tonne then leaves its site short by that much.
    float room = cap - firstNeed - cfg.margin;
    if (room < cfg.minExtra) { SetLoad(truck, firstNeed, cap); Remember(truck, res, source, first, firstNeed); return "no room"; }
    if (ExtendConstructionMixed(world, truck, office, res, load)) return nullptr;

    Candidate cand[64];
    int nc = 0;
    for (size_t i = 0, n = Count(office, B_OFFICE_SITES, 8); i < n && nc < 64; ++i) {
        BYTE* site = Ptr(Item(office, B_OFFICE_SITES, 8, i), 0);
        if (!site || site == first) continue;
        if (cfg.maxDistance > 0.0f && Distance(first, site) > cfg.maxDistance) continue;
        float transit = 0.0f;
        float need = g_need(world, site, res, 1, &transit);
        if (need >= cfg.minExtra) cand[nc++] = { site, need };
    }
    if (!nc) { SetLoad(truck, firstNeed, cap); Remember(truck, res, source, first, firstNeed); return "no other site needs it"; }

    Plan plan = {};
    plan.res = res; plan.source = source;
    plan.s[plan.n++] = { first, 1, firstNeed };
    BYTE* last = first;
    float extra = 0.0f;
    while (plan.n < 1 + cfg.maxExtra && room >= cfg.minExtra) {
        int best = -1;
        float bestD = 1e30f;
        for (int i = 0; i < nc; ++i) {
            if (!cand[i].site) continue;
            float d = Distance(last, cand[i].site);
            if (d < bestD) { bestD = d; best = i; }
        }
        if (best < 0) break;
        BYTE* site = cand[best].site;
        float amount = cand[best].need < room ? cand[best].need : room;
        cand[best].site = 0;

        int after = plan.s[plan.n - 1].index;
        size_t before = Count(truck, V_STOPS, 8);
        g_insertStop(truck, site, after, 1);
        if (Count(truck, V_STOPS, 8) != before + 1 || Stop(truck, after + 1) != site ||
            Count(truck, V_RECORDS, REC_SIZE) != before + 1) {
            Logf("EfficientLogistics  truck %p: stop not inserted as expected, trip left at %d sites", truck, plan.n);
            break;
        }
        // The new stop unloads, as the dispatch sets up the first site.
        BYTE* rec = Record(truck, after + 1);
        rec[REC_LOAD_ON]   = 0;
        rec[REC_UNLOAD_ON] = 1;
        Set<float>(rec, REC_UNLOAD, 1.0f);

        plan.s[plan.n++] = { site, after + 1, amount };
        room  -= amount;
        extra += amount;
        last   = site;
    }
    if (plan.n < 2) { SetLoad(truck, firstNeed, cap); Remember(truck, res, source, first, firstNeed); return "nothing inserted"; }

    SetLoad(truck, firstNeed + extra, cap);             // the inserts may have moved the records

    EnterCriticalSection(&g_lock);
    g_plans[truck] = plan;
    LeaveCriticalSection(&g_lock);

    if (cfg.log) {
        char line[512];
        int k = _snprintf_s(line, sizeof(line), _TRUNCATE, "EfficientLogistics  truck %p: load %.1f of %.1f (was %.1f), sites",
                            truck, firstNeed + extra, cap, firstNeed);
        for (int i = 0; i < plan.n && k > 0; ++i)
            k += _snprintf_s(line + k, sizeof(line) - k, _TRUNCATE, " %p=%.1f", plan.s[i].site, plan.s[i].amount);
        Logf("%s", line);
    }
    return 0;
}

static char HookDispatch(BYTE* world, BYTE* job, BYTE* office)
{
    BYTE* truck = job ? Ptr(job, J_TRUCK) : 0;
    if (truck) {
        if (ConstructionManifest(truck)) ClearReturnedConstruction(truck);
        EnterCriticalSection(&g_lock);
        auto it = g_plans.find(truck);
        bool had = it != g_plans.end();
        if (had) g_plans.erase(it);
        LeaveCriticalSection(&g_lock);
        if (had && cfg.log) {
            float left = CargoTotal(truck);
            if (left > 0.05f) Logf("EfficientLogistics  truck %p: new job with %.2f left on board", truck, left);
        }
    }
    // The tick builds all its jobs first and hands them out one by one, so a
    // job may predate a trip extended earlier in the same tick. Its need is
    // taken again, in transit included: nothing left -> no trip, less ->
    // a smaller load. A site that needs only a few hundredths from the start
    // still gets its trip: only a need that has dropped since the job counts
    // as served.
    BYTE* site = job ? Ptr(job, J_SITE) : 0;
    BYTE* res  = job ? Ptr(job, J_RESOURCE) : 0;
    if (truck && site && res && Ptr(job, J_SOURCE) && res != Ptr(world, W_WORKERS)) {
        float transit = 0.0f;
        float fresh = g_need(world, site, res, 1, &transit);
        float had = Get<float>(job, J_NEED);
        if (fresh <= 0.0f || (fresh < 0.05f && fresh < had - 0.01f)) {
            if (cfg.log) Logf("EfficientLogistics  truck %p: no trip, site %p already served (need was %.2f)", truck, site, had);
            return 0;
        }
        if (fresh < had - 0.05f) {
            float cap = g_capacity(truck, res, 1, 0);
            if (cap > 0.0f) {
                float load = fresh / cap;
                Set<float>(job, J_NEED, fresh);
                Set<float>(job, J_LOAD, load > 1.0f ? 1.0f : load);
                if (cfg.log) Logf("EfficientLogistics  truck %p: site %p needs %.2f now, not %.2f", truck, site, fresh, had);
            }
        }
    }
    char r = g_dispatch(world, job, office);
    if (r && job && office) {
        const char* why = Extend(world, job, office);
        if (why && cfg.log)
            Logf("EfficientLogistics  truck %p: one site %p (%s); need %.2f, load %.2f", Ptr(job, J_TRUCK), Ptr(job, J_SITE), why,
                 Get<float>(job, J_NEED),
                 truck && Count(truck, V_RECORDS, REC_SIZE) ? Get<float>(Record(truck, 0), REC_LOAD) : -1.0f);
    }
    return r;
}

// ---------------------------------------------------------------- trace (ini trace_others)
// Research for other vehicles (distribution offices ...): FUN_1406afac0 is
// hooked inline and each stop given to a vehicle whose workplace is not a
// construction office goes to the log with the caller, the workplace's type
// id and what the stop loads / unloads. The first 400 only.
static FnInsertStop g_insertTramp;

static int TypeId(const BYTE* building)
{
    if (!building || !ReadablePtr(building + 0x318, 8)) return -1;
    BYTE* type = Ptr(building, 0x318);
    if (!type || !ReadablePtr(type + 0x368, 4)) return -1;
    return Get<int>(type, 0x368);
}

static char HookInsertStop(BYTE* truck, BYTE* building, int after, char raw)
{
    BYTE* ret = (BYTE*)__builtin_return_address(0);
    char r = g_insertTramp(truck, building, after, raw);
    static LONG traced;
    if (!truck || !ReadablePtr(truck + V_TYPE, 8)) return r;
    int work = TypeId(Ptr(truck, V_OFFICE));
    if (work == 0xC || work == 0x1C || work == 0x6A || work < 0) return r;
    BYTE* type = Ptr(truck, V_TYPE);
    int cls = type && ReadablePtr(type + T_CLASS, 4) ? Get<int>(type, T_CLASS) : -1;
    if (InterlockedIncrement(&traced) > 400) return r;
    size_t n = Count(truck, V_STOPS, 8);
    int at = -1;
    for (size_t i = 0; i < n; ++i) if (Stop(truck, i) == building) at = (int)i;
    char recs[160] = "";
    if (at >= 0 && (size_t)at < Count(truck, V_RECORDS, REC_SIZE)) {
        BYTE* rec = Record(truck, at);
        _snprintf_s(recs, sizeof(recs), _TRUNCATE, "load %d %.2f (filter %d), unload %d %.2f (filter %d)",
                    rec[REC_LOAD_ON], Get<float>(rec, REC_LOAD), (int)Count(rec, 0x08, 16),
                    rec[REC_UNLOAD_ON], Get<float>(rec, REC_UNLOAD), (int)Count(rec, 0xD0, 16));
    }
    Logf("EfficientLogistics  [trace] stop from +%06llX: vehicle %p class %d, workplace %p type 0x%X, building %p type 0x%X, "
         "after %d raw %d -> stop %d of %d; %s; cargo %.2f",
         (unsigned long long)(ret - 5 - g_exeBase), truck, cls, Ptr(truck, V_OFFICE), work, building, TypeId(building),
         after, (int)raw, at, (int)n, recs, CargoTotal(truck));
    return r;
}

// ---------------------------------------------------------------- logistics
// A road distribution office hands a truck the first job of its list that
// FUN_1401f8c20 accepts (FUN_140200000): source -> one destination ->
// office, the load at the source = that destination's free space. The plugin
// combines the office's compatible jobs from the same source.
//
// Cargo in transit lives on the buildings (building+0x9D0 / +0x9B8: vector of
// {resource*, float}), rebuilt every tick from the trucks' schedules
// (FUN_1401523b0 -> FUN_14044dd60): an unload stop ahead counts the whole
// truck while it is empty, and a stop the plugin added counts nothing (no
// unload filter). The two calls of the rebuild are redirected and corrected
// from the plan: each destination counts its share.
typedef unsigned long long (*FnLogDispatch)(BYTE* world, BYTE* truck, BYTE* office);
typedef char (*FnAccept)(BYTE* world, BYTE* job, BYTE* truck, BYTE* office);
typedef void (*FnJobUpdate)(BYTE* world, BYTE* office, BYTE* job);
typedef void (*FnRegister)(BYTE* world, BYTE* truck);
typedef void (*FnCopySettings)(BYTE* half, BYTE* settings);
typedef void (*FnReserveFilter)(BYTE* vector, size_t additional);
typedef void (*FnRefreshLoad)(BYTE* truck);
typedef char (*FnTransfer)(BYTE* truck, BYTE* target, BYTE* parent, char flags,
                           char a, char b, char c, char d);
typedef BYTE* (*FnConstructionSource)(BYTE* world, BYTE* resource, BYTE* office, char check);
typedef char (*FnConstructionStock)(BYTE* world, BYTE* resource, BYTE* source, float minimum);

static FnLogDispatch g_logDispatch;
static FnAccept      g_accept;
static FnJobUpdate   g_jobUpdate;
static FnRegister    g_registerA;   // into building+0x9B8
static FnRegister    g_registerB;   // into building+0x9D0
static FnCopySettings g_copySettings;
static FnReserveFilter g_reserveFilter;
static FnRefreshLoad g_refreshLoad;
static FnTransfer g_transfer;
static FnConstructionSource g_constructionSource;
static FnConstructionStock g_constructionStock;
static BYTE* g_world;
static bool g_mixedHooks;

static std::unordered_map<BYTE*, Plan> g_lplans;    // by truck, under g_lock

#define TYPE_SUPPLY_BASE 0x2B
#define TYPE_CONSTRUCTION_OFFICE 0x0C
#define TYPE_CUSTOMS 0x14

// The amount of res on board (the game takes the last entry).
static float CargoOf(const BYTE* truck, const BYTE* res)
{
    float a = 0.0f;
    for (size_t i = 0, n = Count(truck, V_CARGO, 16); i < n; ++i)
        if (Ptr(Item(truck, V_CARGO, 16, i), 0) == res) a = Get<float>(Item(truck, V_CARGO, 16, i), 8);
    return a;
}

static bool FilterHas(const BYTE* rec, size_t off, const BYTE* res)
{
    for (size_t i = 0, n = Count(rec, off, 16); i < n; ++i)
        if (Ptr(Item(rec, off, 16, i), 0) == res) return true;
    return false;
}

static void AddReserved(BYTE* building, size_t list, const BYTE* res, float delta)
{
    for (size_t i = 0, n = Count(building, list, 16); i < n; ++i) {
        BYTE* e = Item(building, list, 16, i);
        if (Ptr(e, 0) == res) { Set<float>(e, 8, Get<float>(e, 8) + delta); return; }
    }
}

static float UnitCapacity(const BYTE* truck, const BYTE* res)
{
    BYTE* type = Ptr(truck, V_TYPE);
    if (!type) return 0.0f;
    int cls = Get<int>(type, T_CLASS);
    if (cls < 0 || cls > 64) return 0.0f;
    return Get<float>(res, R_UNIT + cls * 0x20) * Get<float>(type, T_CAPACITY);
}

struct CargoFilter {
    BYTE* resource;
    float amount;          // amount planned in tonnes (negative after loading is done)
    uint32_t tag;
};
static_assert(sizeof(CargoFilter) == 16);
static constexpr uint32_t mixedTag = 0x454c4d43;
static constexpr uint32_t constructionTag = 0x454c434f;
static constexpr size_t maxMixedCargo = 1 + MAX_EXTRA;

static CargoFilter ReadFilter(const BYTE* rec, size_t off, size_t i)
{
    return Get<CargoFilter>(Item(rec, off, sizeof(CargoFilter), i), 0);
}

static void AppendFilter(BYTE* rec, size_t off, const CargoFilter& entry)
{
    BYTE* end = Ptr(rec, off + 8);
    Set(end, 0, entry);
    Set(rec, off + 8, end + sizeof(entry));
}

// A tagged filter belongs to the mod even after the truck has loaded a save.
static BYTE* MixedLoadRecord(const BYTE* truck)
{
    if (!Count(truck, V_RECORDS, REC_SIZE)) return nullptr;
    BYTE* rec = Record(truck, 0);
    const size_t count = Count(rec, REC_FILTER, sizeof(CargoFilter));
    if (!rec[REC_LOAD_ON] || count < 2 || count > maxMixedCargo) return nullptr;
    const uint32_t tag = ReadFilter(rec, REC_FILTER, 0).tag;
    if (tag != mixedTag && tag != constructionTag) return nullptr;
    BYTE* office = Ptr(truck, V_OFFICE);
    const size_t stops = Count(truck, V_STOPS, 8);
    if (stops < 3 || stops > maxMixedCargo + 2 || Count(truck, V_RECORDS, REC_SIZE) != stops ||
        !Stop(truck, 0) || Stop(truck, stops - 1) != office ||
        TypeId(office) != (tag == constructionTag ? TYPE_CONSTRUCTION_OFFICE : TYPE_SUPPLY_BASE)) return nullptr;
    return rec;
}

static BYTE* ConstructionManifest(const BYTE* truck)
{
    BYTE* rec = MixedLoadRecord(truck);
    return rec && ReadFilter(rec, REC_FILTER, 0).tag == constructionTag ? rec : nullptr;
}

static void ClearReturnedConstruction(BYTE* truck)
{
    // TODO: replace blanket discard-on-return with a proper leftover cargo
    // handling system (e.g. re-routing/reusing remaining materials on the next trip).
    if (!cfg.clearRest || !truck || !g_discard) return;
    const size_t stops = Count(truck, V_STOPS, 8);
    const int at = Get<int>(truck, V_STOP_INDEX);
    if (stops < 3 || at < (int)stops - 1) return;
    const float left = CargoTotal(truck);
    if (left > 0.0f) {
        g_discard(truck, 0);
        if (cfg.log) Logf("EfficientLogistics  [construction mixed] truck %p: returned with %.2f t left, discarded",
                          truck, left);
    }
}

static float ConstructionTransit(const BYTE* truck, const BYTE* site, const BYTE* resource)
{
    const auto at = std::max(0, Get<int>(truck, V_STOP_INDEX));
    const size_t stops = Count(truck, V_STOPS, 8);
    bool pendingPickup = false;
    if (at == 0) {
        BYTE* pickup = Record(truck, 0);
        for (size_t j = 0, count = Count(pickup, REC_FILTER, sizeof(CargoFilter)); j < count; ++j) {
            const auto load = ReadFilter(pickup, REC_FILTER, j);
            if (load.resource == resource && load.amount > 0.0f) { pendingPickup = true; break; }
        }
    }
    float remaining = CargoOf(truck, resource);
    for (size_t stop = std::max(1, at); stop + 1 < stops; ++stop) {
        BYTE* rec = Record(truck, stop);
        if (!rec[REC_UNLOAD_ON]) continue;
        for (size_t i = 0, n = Count(rec, REC_UNLOAD_FILTER, sizeof(CargoFilter)); i < n; ++i) {
            const auto entry = ReadFilter(rec, REC_UNLOAD_FILTER, i);
            if (entry.resource != resource || entry.tag != constructionTag) continue;
            const float share = !(entry.amount > 0.0f) ? 0.0f :
                pendingPickup ? entry.amount : std::min(entry.amount, remaining);
            if (Stop(truck, stop) == site) return share;
            if (!pendingPickup && share > 0.0f) remaining = std::max(0.0f, remaining - share);
            break;
        }
    }
    return 0.0f;
}

static void RegisterMixed(const BYTE* truck, const BYTE* rec, size_t list)
{
    const int at = Get<int>(truck, V_STOP_INDEX);
    if (at < 0) return;
    const size_t stops = Count(truck, V_STOPS, 8);
    for (size_t i = 0, n = Count(rec, REC_FILTER, sizeof(CargoFilter)); i < n; ++i) {
        const auto load = ReadFilter(rec, REC_FILTER, i);
        const float cargo = CargoOf(truck, load.resource);
        if (at == 0 && load.amount > cargo)
            AddReserved(Stop(truck, 0), list, load.resource, cargo - load.amount);
        float remaining = at == 0 && load.amount > 0.0f ? load.amount : cargo;
        for (size_t stop = std::max(1, at); stop + 1 < stops; ++stop) {
            BYTE* building = Stop(truck, stop);
            BYTE* settings = Record(truck, stop);
            if (!building || !settings[REC_UNLOAD_ON]) continue;
            bool found = false;
            CargoFilter unload = {};
            for (size_t j = 0, m = Count(settings, REC_UNLOAD_FILTER, sizeof(CargoFilter)); j < m; ++j) {
                const auto entry = ReadFilter(settings, REC_UNLOAD_FILTER, j);
                if (entry.resource == load.resource) { found = true; unload = entry; break; }
            }
            if (!found) continue;
            if (load.tag == constructionTag) {
                AddReserved(building, list, load.resource, ConstructionTransit(truck, building, load.resource));
                continue;
            }
            if (unload.tag == mixedTag && unload.amount > 0.0f) {
                const float share = std::min(unload.amount, remaining);
                AddReserved(building, list, load.resource, share);
                remaining = std::max(0.0f, remaining - share);
                if (remaining <= 0.0f) break;
                continue;
            }
            // Legacy mixed saves (v1.2.0) stored 0 in delivery filters and one destination per resource.
            AddReserved(building, list, load.resource, remaining);
            break;
        }
    }
}

static void HookRefreshLoad(BYTE* truck)
{
    // Stock recalculates a one-resource load against just the next stop.
    if (!MixedLoadRecord(truck)) g_refreshLoad(truck);
}

static char UnloadConstruction(BYTE* truck, BYTE* rec, int stop, BYTE* target, BYTE* parent,
                               char flags, char a, char b, char c, char d)
{
    BYTE* site = Stop(truck, stop);
    BYTE* begin = Ptr(rec, REC_UNLOAD_FILTER);
    BYTE* end = Ptr(rec, REC_UNLOAD_FILTER + 8);
    for (BYTE* item = begin; item && item != end; item += sizeof(CargoFilter)) {
        const auto entry = Get<CargoFilter>(item, 0);
        if (entry.tag != constructionTag || !(entry.amount > 0.0f)) continue;
        // The construction transfer may discard a small surplus. Check demand
        // before calling it so it cannot clear cargo assigned to a later stop.
        if (CargoOf(truck, entry.resource) > 0.001f &&
            g_need(g_world, site, entry.resource, 0, nullptr) > 0.0f) {
            Set(rec, REC_UNLOAD_FILTER, item);
            Set(rec, REC_UNLOAD_FILTER + 8, item + sizeof(CargoFilter));
            const char done = g_transfer(truck, target, parent, flags, a, b, c, d);
            Set(rec, REC_UNLOAD_FILTER, begin);
            Set(rec, REC_UNLOAD_FILTER + 8, end);
            if (!done) return 0;
        }
        Set(item, 8, -entry.amount);
        Set(truck, V_IDLE_TIME, 0.0f);
        if (cfg.log) Logf("EfficientLogistics  [construction mixed] truck %p: unload of %p at %p complete, %.3f t left",
                          truck, entry.resource, site, CargoOf(truck, entry.resource));
        Set(truck, V_TRANSFER_PHASE, 0);
        return 0;
    }
    if (cfg.clearRest && (size_t)stop + 2 == Count(truck, V_STOPS, 8) && CargoTotal(truck) > 0.0f)
        g_discard(truck, 0);
    Set(truck, V_TRANSFER_PHASE, 2);
    return 1;
}

static char HookTransfer(BYTE* truck, BYTE* target, BYTE* parent, char flags,
                         char a, char b, char c, char d)
{
    const int stop = Get<int>(truck, V_STOP_INDEX);
    BYTE* rec = MixedLoadRecord(truck);
    if (!rec || stop < 0 || (size_t)stop + 1 >= Count(truck, V_STOPS, 8) ||
        Ptr(truck, V_SERVICE) != Stop(truck, stop))
        return g_transfer(truck, target, parent, flags, a, b, c, d);
    if (stop > 0) {
        BYTE* delivery = Record(truck, stop);
        if (ReadFilter(rec, REC_FILTER, 0).tag == constructionTag && delivery[REC_UNLOAD_ON] &&
            Count(delivery, REC_UNLOAD_FILTER, sizeof(CargoFilter)))
            return UnloadConstruction(truck, delivery, stop, target, parent, flags, a, b, c, d);
        return g_transfer(truck, target, parent, flags, a, b, c, d);
    }

    // Native transfer accepts one total load threshold per stop. Present one
    // resource at a time at the pickup, and cap that step by its remaining share.
    // The full filter is available to the scheduler, save system and vehicle UI.
    BYTE* begin = Ptr(rec, REC_FILTER);
    BYTE* end = Ptr(rec, REC_FILTER + 8);
    const float combined = Get<float>(rec, REC_LOAD);
    for (BYTE* item = begin; item != end; item += sizeof(CargoFilter)) {
        auto entry = Get<CargoFilter>(item, 0);
        if (entry.amount <= 0.0f) continue;
        const float capacity = UnitCapacity(truck, entry.resource);
        const float remaining = entry.amount - CargoOf(truck, entry.resource);
        const bool transfer = capacity > 0.0f && remaining > 0.001f;
        if (transfer) {
            const float limit = Get<float>(truck, V_LOADED) + remaining / capacity;
            Set(rec, REC_LOAD, std::min(limit, 0.99999f));
            Set(rec, REC_FILTER, item);
            Set(rec, REC_FILTER + 8, item + sizeof(CargoFilter));
            const char done = g_transfer(truck, target, parent, flags, a, b, c, d);
            Set(rec, REC_FILTER, begin);
            Set(rec, REC_FILTER + 8, end);
            Set(rec, REC_LOAD, combined);
            if (!done) return 0;
        }
        Set(item, 8, -entry.amount);
        Set(truck, V_IDLE_TIME, 0.0f);
        if (cfg.log) Logf("EfficientLogistics  [mixed] truck %p loaded %p: %.3f / %.3f t",
                          truck, entry.resource, CargoOf(truck, entry.resource), entry.amount);
        if (transfer) {
            if (item + sizeof(CargoFilter) == end) return 1;
            // Native transfer marked the stop complete after one resource.
            // Keep the loading phase active while more entries remain.
            Set(truck, V_TRANSFER_PHASE, 1);
            return 0;
        }
    }
    Set(truck, V_TRANSFER_PHASE, 2);
    return 1;
}

// What FUN_14044dd60 puts on an unload stop for res (vehicles of class 0x11
// are not planned).
static float GameReserved(const BYTE* truck, const BYTE* rec, const BYTE* res, float unitCap)
{
    if (!rec[REC_UNLOAD_ON] || !FilterHas(rec, 0xD0, res)) return 0.0f;
    float cargo = CargoOf(truck, res);
    if (cargo <= 0.0f) return unitCap;
    if (Ptr(truck, 0x528) == 0) return cargo;
    BYTE* rec0 = Record(truck, 0);
    if (rec0[REC_LOAD_ON] == 0) return cargo;
    return unitCap * Get<float>(rec0, REC_LOAD);
}

// Plan minus game on every destination still ahead.
static void CorrectReserved(const BYTE* truck, const Plan& p, size_t list, float unitCap)
{
    int at = Get<int>(truck, V_STOP_INDEX);
    if (at < 0) return;
    float cargo = CargoOf(truck, p.res);
    for (int i = 0; i < p.n; ++i) {
        if (p.s[i].index < at) continue;
        float want = p.s[i].amount;
        if (p.s[i].index == at && cargo < want) want = cargo;
        float game = GameReserved(truck, Record(truck, p.s[i].index), p.res, unitCap);
        if (want != game) AddReserved(p.s[i].site, list, p.res, want - game);
    }
}

static void CorrectFor(BYTE* truck, size_t list)
{
    EnterCriticalSection(&g_lock);
    auto it = g_lplans.find(truck);
    if (it != g_lplans.end()) {
        const Plan& p = it->second;
        int at = Get<int>(truck, V_STOP_INDEX);
        if (!PlanValid(truck, p) || at > p.s[p.n - 1].index) g_lplans.erase(it);
        else CorrectReserved(truck, p, list, UnitCapacity(truck, p.res));
    }
    LeaveCriticalSection(&g_lock);
}


static void HookRegisterA(BYTE* world, BYTE* truck)
{
    if (truck && g_mixedHooks) {
        if (BYTE* rec = MixedLoadRecord(truck)) {
            if (ReadFilter(rec, REC_FILTER, 0).tag == constructionTag) ClearReturnedConstruction(truck);
            RegisterMixed(truck, rec, B_RESERVED_A);
            return;
        }
    }
    g_registerA(world, truck);
    if (truck) CorrectFor(truck, B_RESERVED_A);
}

static void HookRegisterB(BYTE* world, BYTE* truck)
{
    if (truck && g_mixedHooks) {
        if (BYTE* rec = MixedLoadRecord(truck)) {
            if (ReadFilter(rec, REC_FILTER, 0).tag == constructionTag) ClearReturnedConstruction(truck);
            RegisterMixed(truck, rec, B_RESERVED_B);
            return;
        }
    }
    g_registerB(world, truck);
    if (truck) CorrectFor(truck, B_RESERVED_B);
}

struct LogCandidate { BYTE* dest; BYTE* job; float free; };

static void InitDelivery(BYTE* rec, BYTE* settings, const BYTE* job)
{
    if (settings) {
        g_copySettings(rec, settings);
        g_copySettings(rec + REC_UNLOAD_ON, settings + REC_UNLOAD_ON);
    }
    Set(rec, REC_UNLOAD_FILTER + 8, Ptr(rec, REC_UNLOAD_FILTER));
    Set<BYTE*>(rec, 0x190, nullptr);
    rec[REC_LOAD_ON] = 0;
    rec[REC_UNLOAD_ON] = 1;
    Set(rec, REC_LOAD, 1.0f);
    Set(rec, REC_UNLOAD, 1.0f);
    if (job[0x78]) rec[0xF0] = 0;
}

static float AvailableForPickup(const BYTE* office, const BYTE* job)
{
    const int linkIndex = Get<int>(job, LJ_SOURCE_LINK);
    if (linkIndex < 0 || (size_t)linkIndex >= Count(office, B_LINKS, 8)) return 0.0f;
    BYTE* link = Ptr(Item(office, B_LINKS, 8, linkIndex), 0);
    BYTE* settings = link ? Ptr(link, 0x10) : nullptr;
    if (!settings) return 0.0f;
    return (float)(Get<double>(job, LJ_AVAILABLE) -
                   Get<float>(settings, REC_LOAD) * Get<double>(job, LJ_STOCK_CAP));
}

static bool CanMixCargo(const BYTE* truck)
{
    const BYTE* type = Ptr(truck, V_TYPE);
    if (!type) return false;
    const int cls = Get<int>(type, T_CLASS);
    return cfg.mixedCargo && g_mixedHooks && (cls == 0 || cls == 1) &&
           Get<int>(truck, V_STOP_INDEX) == 0 && CargoTotal(truck) == 0.0f &&
           !Ptr(truck, 0x398) && !Count(truck, 0x3A0, 8);
}

static bool ExtendConstructionMixed(BYTE* world, BYTE* truck, BYTE* office, BYTE* primary, float load)
{
    if (!CanMixCargo(truck) || !g_constructionSource || !g_constructionStock ||
        TypeId(office) != TYPE_CONSTRUCTION_OFFICE) return false;
    BYTE* source = Stop(truck, 0);
    BYTE* first = Stop(truck, 1);
    BYTE* pickup = Record(truck, 0);
    BYTE* delivery = Record(truck, 1);
    if (!pickup[REC_LOAD_ON] || !delivery[REC_UNLOAD_ON] ||
        Count(pickup, REC_FILTER, sizeof(CargoFilter)) != 1 ||
        Count(delivery, REC_UNLOAD_FILTER, sizeof(CargoFilter)) != 1 ||
        !FilterHas(pickup, REC_FILTER, primary) || !FilterHas(delivery, REC_UNLOAD_FILTER, primary))
        return false;
    const float primaryCapacity = UnitCapacity(truck, primary);
    if (!(primaryCapacity > 0.0f && load > 0.0f && load < 1.0f)) return false;

    const float primaryNeed = load * primaryCapacity;
    const float primaryLoad = std::min(primaryNeed + cfg.margin, primaryCapacity);
    CargoFilter manifest[maxMixedCargo] = {{primary, primaryLoad, constructionTag}};
    BYTE* stops[maxMixedCargo] = {first};
    struct PlannedDelivery { size_t stop; BYTE* resource; float amount; };
    PlannedDelivery planned[maxMixedCargo] = {{0, primary, primaryNeed}};
    size_t stopCount = 1;
    size_t count = 1;
    size_t plannedCount = 1;
    float used = primaryLoad / primaryCapacity;
    const bool customs = TypeId(source) == TYPE_CUSTOMS;
    for (int extra = 0; extra < cfg.maxExtra; ++extra) {
        BYTE* chosen = nullptr;
        BYTE* chosenSite = nullptr;
        size_t chosenStop = 0;
        size_t chosenManifest = 0;
        float chosenCapacity = 0.0f;
        float chosenNeed = 0.0f;
        float chosenPickupDelta = 0.0f;
        float bestDistance = INFINITY;
        for (size_t i = 0, n = Count(truck, V_CARGO, sizeof(CargoFilter)); i < n; ++i) {
            BYTE* res = Ptr(Item(truck, V_CARGO, sizeof(CargoFilter), i), 0);
            if (!res || res == Ptr(world, W_WORKERS) || res == Ptr(world, W_SPECIAL)) continue;
            size_t manifestIdx = count;
            for (size_t m = 0; m < count; ++m)
                if (manifest[m].resource == res) { manifestIdx = m; break; }
            const bool isNew = manifestIdx == count;
            const float cap = UnitCapacity(truck, res);
            const float rawRoom = cap * (1.0f - used);
            const float room = isNew ? rawRoom - cfg.margin : rawRoom;
            if (!(room >= cfg.minExtra) || g_capacity(truck, res, 1, 0) <= 0.0f) continue;
            if (res != primary && g_constructionSource(world, res, office, 1) != source) continue;

            const auto consider = [&](BYTE* site) {
                if (!site || site == source || site == office ||
                    (cfg.maxDistance > 0.0f && Distance(first, site) > cfg.maxDistance)) return;
                const size_t index = std::find(stops, stops + stopCount, site) - stops;
                if (index < stopCount) {
                    for (size_t p = 0; p < plannedCount; ++p)
                        if (planned[p].stop == index && planned[p].resource == res) return;
                }
                const float distance = index < stopCount ? -1.0f : Distance(stops[stopCount - 1], site);
                if (distance >= bestDistance) return;
                const float need = g_need(world, site, res, 1, nullptr);
                const float amount = std::min(need, room);
                if (!(amount >= cfg.minExtra)) return;
                const float pickupDelta = isNew ? amount + cfg.margin : amount;
                const float totalLoad = (isNew ? 0.0f : manifest[manifestIdx].amount) + pickupDelta;
                if (!customs && !g_constructionStock(world, res, source, totalLoad)) return;
                chosen = res;
                chosenSite = site;
                chosenStop = index;
                chosenManifest = manifestIdx;
                chosenCapacity = cap;
                chosenNeed = amount;
                chosenPickupDelta = pickupDelta;
                bestDistance = distance;
            };
            consider(first);
            for (size_t j = 0, sites = Count(office, B_OFFICE_SITES, 8); j < sites; ++j)
                consider(Ptr(Item(office, B_OFFICE_SITES, 8, j), 0));
        }
        if (!chosen) break;

        if (chosenStop == stopCount) stops[stopCount++] = chosenSite;
        planned[plannedCount++] = {chosenStop, chosen, chosenNeed};
        if (chosenManifest == count) manifest[count++] = {chosen, chosenPickupDelta, constructionTag};
        else manifest[chosenManifest].amount += chosenPickupDelta;
        used += chosenPickupDelta / chosenCapacity;
    }
    if (count == 1) return false;

    size_t committedStops = 1;
    for (size_t s = 1; s < stopCount; ++s) {
        const size_t before = Count(truck, V_STOPS, 8);
        g_insertStop(truck, stops[s], (int)s, 1);
        if (Count(truck, V_STOPS, 8) != before + 1 ||
            Count(truck, V_RECORDS, REC_SIZE) != before + 1 ||
            Stop(truck, s + 1) != stops[s]) break;
        BYTE* added = Record(truck, s + 1);
        added[REC_LOAD_ON] = 0;
        added[REC_UNLOAD_ON] = 1;
        Set(added, REC_UNLOAD, 1.0f);
        Set(added, REC_UNLOAD_FILTER + 8, Ptr(added, REC_UNLOAD_FILTER));
        ++committedStops;
    }
    CargoFilter finalManifest[maxMixedCargo] = {{primary, primaryLoad, constructionTag}};
    size_t finalCount = 1;
    float finalUsed = primaryLoad / primaryCapacity;
    for (size_t p = 1; p < plannedCount; ++p) {
        if (planned[p].stop >= committedStops) continue;
        delivery = Record(truck, planned[p].stop + 1);
        g_reserveFilter(delivery + REC_UNLOAD_FILTER, 1);
        AppendFilter(delivery, REC_UNLOAD_FILTER, {planned[p].resource, planned[p].amount, constructionTag});
        size_t m = 0;
        for (; m < finalCount; ++m)
            if (finalManifest[m].resource == planned[p].resource) break;
        const bool isNew = m == finalCount;
        const float delta = isNew ? planned[p].amount + cfg.margin : planned[p].amount;
        if (isNew) finalManifest[finalCount++] = {planned[p].resource, delta, constructionTag};
        else finalManifest[m].amount += delta;
        finalUsed += delta / UnitCapacity(truck, planned[p].resource);
    }
    if (finalCount == 1) return false;

    Set(Item(Record(truck, 1), REC_UNLOAD_FILTER, sizeof(CargoFilter), 0), 0,
        CargoFilter{primary, primaryNeed, constructionTag});
    pickup = Record(truck, 0);
    g_reserveFilter(pickup + REC_FILTER, finalCount - 1);
    Set(pickup, REC_FILTER + 8, Ptr(pickup, REC_FILTER));
    for (size_t i = 0; i < finalCount; ++i) AppendFilter(pickup, REC_FILTER, finalManifest[i]);
    Set(pickup, REC_LOAD, std::min(finalUsed, 1.0f));
    pickup[REC_LOAD_WAIT] = 0;
    if (cfg.log) Logf("EfficientLogistics  [construction mixed] truck %p: %zu resources to %zu sites, %.1f%% full",
                      truck, finalCount, committedStops, finalUsed * 100.0f);
    return true;
}

static bool ExtendMixed(BYTE* world, BYTE* truck, BYTE* office, BYTE* settings, BYTE* primary, float load)
{
    // Covered and open hulls share their cargo space. Tankers and other
    // specialty vehicles use separate loading rules.
    if (!CanMixCargo(truck)) return false;

    BYTE* source = Stop(truck, 0);
    BYTE* first = Stop(truck, 1);
    BYTE* firstRec = Record(truck, 1);
    if (!firstRec[REC_UNLOAD_ON] || Count(firstRec, REC_UNLOAD_FILTER, sizeof(CargoFilter)) != 1 ||
        !FilterHas(firstRec, REC_UNLOAD_FILTER, primary)) return false;
    const float primaryCapacity = UnitCapacity(truck, primary);
    if (!(primaryCapacity > 0.0f && load > 0.0f)) return false;

    const float primaryShare = load * primaryCapacity;
    BYTE* stops[maxMixedCargo] = {first};
    BYTE* stopJob[maxMixedCargo] = {nullptr};
    size_t stopCount = 1;
    CargoFilter manifest[maxMixedCargo] = {{primary, primaryShare, mixedTag}};
    float addedForManifest[maxMixedCargo] = {0.0f};
    size_t count = 1;
    struct PlannedLogDelivery { size_t stop; BYTE* resource; float amount; BYTE* job; };
    PlannedLogDelivery planned[maxMixedCargo] = {{0, primary, primaryShare, nullptr}};
    size_t plannedCount = 1;
    float used = load;
    BYTE* last = first;
    for (int extra = 0; extra < cfg.maxExtra; ++extra) {
        BYTE* bestJob = nullptr;
        size_t bestStop = 0;
        size_t bestManifest = 0;
        float bestAmount = 0.0f;
        float bestCapacity = 0.0f;
        float bestDistance = INFINITY;
        for (size_t i = 0, n = Count(office, B_JOBS, 0x80); i < n; ++i) {
            BYTE* job = Item(office, B_JOBS, 0x80, i);
            BYTE* res = Ptr(job, LJ_RESOURCE);
            BYTE* dest = Ptr(job, LJ_DEST);
            if (!res || !dest || Ptr(job, LJ_SOURCE) != source || res == Ptr(world, W_SPECIAL) ||
                dest == source || dest == office || TypeId(dest) == 0x14) continue;
            if (cfg.maxDistance > 0.0f && Distance(first, dest) > cfg.maxDistance) continue;
            const size_t stop = std::find(stops, stops + stopCount, dest) - stops;
            if (stop < stopCount) {
                bool dup = false;
                for (size_t p = 0; p < plannedCount; ++p)
                    if (planned[p].stop == stop && planned[p].resource == res) { dup = true; break; }
                if (dup) continue;
            }
            const float distance = stop < stopCount ? -1.0f : Distance(last, dest);
            if (distance >= bestDistance) continue;

            const float cap = UnitCapacity(truck, res);
            if (!(cap > 0.0f) || g_capacity(truck, res, 0, 0) <= 0.0f) continue;
            size_t manifestIdx = count;
            for (size_t m = 0; m < count; ++m)
                if (manifest[m].resource == res) { manifestIdx = m; break; }
            const float avail = AvailableForPickup(office, job) -
                (manifestIdx < count ? addedForManifest[manifestIdx] : 0.0f);
            const float room = (float)(Get<double>(job, LJ_ROOM) - Get<double>(job, LJ_FILLED)) - 0.05f;
            const float amount = std::min({room, cap * (1.0f - used), avail});
            if (!(amount >= cfg.minExtra) || !g_accept(world, job, truck, office)) continue;
            bestJob = job;
            bestStop = stop;
            bestManifest = manifestIdx;
            bestDistance = distance;
            bestAmount = amount;
            bestCapacity = cap;
        }
        if (!bestJob) break;

        BYTE* dest = Ptr(bestJob, LJ_DEST);
        BYTE* res = Ptr(bestJob, LJ_RESOURCE);
        if (bestStop == stopCount) {
            stops[stopCount] = dest;
            stopJob[stopCount] = bestJob;
            ++stopCount;
            last = dest;
        }
        planned[plannedCount++] = {bestStop, res, bestAmount, bestJob};
        if (bestManifest == count) {
            manifest[count] = {res, bestAmount, mixedTag};
            addedForManifest[count] = bestAmount;
            ++count;
        } else {
            manifest[bestManifest].amount += bestAmount;
            addedForManifest[bestManifest] += bestAmount;
        }
        used += bestAmount / bestCapacity;
    }
    if (count == 1) return false;

    size_t committedStops = 1;
    for (size_t s = 1; s < stopCount; ++s) {
        const size_t before = Count(truck, V_STOPS, 8);
        g_insertStop(truck, stops[s], (int)s, 1);
        if (Count(truck, V_STOPS, 8) != before + 1 || Count(truck, V_RECORDS, REC_SIZE) != before + 1 ||
            Stop(truck, s + 1) != stops[s]) break;
        InitDelivery(Record(truck, s + 1), settings, stopJob[s]);
        ++committedStops;
    }
    CargoFilter finalManifest[maxMixedCargo] = {{primary, primaryShare, mixedTag}};
    size_t finalCount = 1;
    float finalUsed = load;
    BYTE* refreshJobs[maxMixedCargo];
    size_t refreshCount = 0;
    for (size_t p = 1; p < plannedCount; ++p) {
        if (planned[p].stop >= committedStops) continue;
        BYTE* delivery = Record(truck, planned[p].stop + 1);
        g_reserveFilter(delivery + REC_UNLOAD_FILTER, 1);
        AppendFilter(delivery, REC_UNLOAD_FILTER, {planned[p].resource, planned[p].amount, mixedTag});
        size_t m = 0;
        for (; m < finalCount; ++m)
            if (finalManifest[m].resource == planned[p].resource) break;
        if (m == finalCount) finalManifest[finalCount++] = {planned[p].resource, planned[p].amount, mixedTag};
        else finalManifest[m].amount += planned[p].amount;
        finalUsed += planned[p].amount / UnitCapacity(truck, planned[p].resource);
        refreshJobs[refreshCount++] = planned[p].job;
    }
    if (finalCount == 1) return false;

    Set(Item(Record(truck, 1), REC_UNLOAD_FILTER, sizeof(CargoFilter), 0), 0,
        CargoFilter{primary, primaryShare, mixedTag});
    BYTE* rec = Record(truck, 0);
    // Undo the stock dispatch's reservation for its original source and
    // destination before publishing this trip's per-resource reservations.
    AddReserved(source, B_RESERVED_B, primary, primaryCapacity * load);
    AddReserved(first, B_RESERVED_B, primary, -GameReserved(truck, Record(truck, 1), primary, primaryCapacity));
    g_reserveFilter(rec + REC_FILTER, finalCount - 1);
    Set(rec, REC_FILTER + 8, Ptr(rec, REC_FILTER));
    for (size_t i = 0; i < finalCount; ++i) AppendFilter(rec, REC_FILTER, finalManifest[i]);
    Set(rec, REC_LOAD, std::min(finalUsed, 1.0f));
    rec[REC_LOAD_WAIT] = 0;
    RegisterMixed(truck, rec, B_RESERVED_B);
    // Refresh every added job so other-source jobs targeting any of these destinations update too.
    for (size_t i = 0; i < refreshCount; ++i) g_jobUpdate(world, office, refreshJobs[i]);
    if (cfg.log) Logf("EfficientLogistics  [mixed] truck %p: %zu resources to %zu destinations, %.1f%% full",
                      truck, finalCount, committedStops, finalUsed * 100.0f);
    return true;
}

static const char* ExtendLogistics(BYTE* world, BYTE* truck, BYTE* office)
{
    if (TypeId(office) != TYPE_SUPPLY_BASE) return "not a road supply base";
    BYTE* type = Ptr(truck, V_TYPE);
    if (!type) return "no vehicle type";
    int cls = Get<int>(type, T_CLASS);
    if (cls == 7 || cls == 0x11 || cls == 0x12) return "not a plain cargo vehicle";
    if (Count(truck, V_STOPS, 8) != 3 || Count(truck, V_RECORDS, REC_SIZE) != 3) return "not 3 stops";
    BYTE* source = Stop(truck, 0);
    BYTE* first  = Stop(truck, 1);
    if (!source || !first || Stop(truck, 2) != office) return "not source-destination-office";
    BYTE* rec0 = Record(truck, 0);
    if (!rec0[REC_LOAD_ON] || Count(rec0, REC_FILTER, 16) != 1) return "not one resource loaded";
    BYTE* res = Ptr(Item(rec0, REC_FILTER, 16, 0), 0);
    if (!res || res == Ptr(world, W_SPECIAL)) return "special resource";
    if (TypeId(first) == 0x14) return "not a storage trip";

    float cap = g_capacity(truck, res, 0, 0);
    if (!(cap > 0.0f)) return "no capacity";
    float load = Get<float>(rec0, REC_LOAD);
    if (load >= 0.999f) return "already full";
    float firstShare = load * cap;
    float room = cap - firstShare;
    if (room < cfg.minExtra) return "no room";
    // The dispatch sets every stop up from the office's first link.
    BYTE* settings = 0;
    if (Count(office, B_LINKS, 8)) {
        BYTE* link = Ptr(Item(office, B_LINKS, 8, 0), 0);
        if (link) settings = Ptr(link, 0x10);
    }
    if (ExtendMixed(world, truck, office, settings, res, load)) return nullptr;
    if (TypeId(source) == 0x14) return "not a storage trip";

    LogCandidate cand[64];
    int nc = 0;
    for (size_t i = 0, n = Count(office, B_JOBS, 0x80); i < n && nc < 64; ++i) {
        BYTE* job = Item(office, B_JOBS, 0x80, i);
        BYTE* dest = Ptr(job, LJ_DEST);
        if (Ptr(job, LJ_RESOURCE) != res || Ptr(job, LJ_SOURCE) != source || !dest || dest == first) continue;
        if (TypeId(dest) == 0x14) continue;
        bool known = false;
        for (int k = 0; k < nc; ++k) if (cand[k].dest == dest) known = true;
        if (known) continue;
        if (cfg.maxDistance > 0.0f && Distance(first, dest) > cfg.maxDistance) continue;
        if (!g_accept(world, job, truck, office)) continue;
        float free = (float)(Get<double>(job, LJ_ROOM) - Get<double>(job, LJ_FILLED)) - 0.05f;
        if (free >= cfg.minExtra) cand[nc++] = { dest, job, free };
    }
    if (!nc) return "no other destination wants it";

    Plan plan = {};
    plan.res = res; plan.source = source;
    plan.s[plan.n++] = { first, 1, firstShare };
    BYTE* jobs[1 + MAX_EXTRA];
    BYTE* last = first;
    float extra = 0.0f;
    while (plan.n < 1 + cfg.maxExtra && room >= cfg.minExtra) {
        int best = -1;
        float bestD = 1e30f;
        for (int i = 0; i < nc; ++i) {
            if (!cand[i].dest) continue;
            float d = Distance(last, cand[i].dest);
            if (d < bestD) { bestD = d; best = i; }
        }
        if (best < 0) break;
        BYTE* dest = cand[best].dest;
        float amount = cand[best].free < room ? cand[best].free : room;
        BYTE* job = cand[best].job;
        cand[best].dest = 0;

        int after = plan.s[plan.n - 1].index;
        size_t before = Count(truck, V_STOPS, 8);
        g_insertStop(truck, dest, after, 1);
        if (Count(truck, V_STOPS, 8) != before + 1 || Stop(truck, after + 1) != dest ||
            Count(truck, V_RECORDS, REC_SIZE) != before + 1) {
            Logf("EfficientLogistics  truck %p: stop not inserted as expected, trip left at %d destinations", truck, plan.n);
            break;
        }
        // Set up as the dispatch does its destination: the office's
        // settings (fill limits and the other conditions) copied in, the
        // unload filter left empty.
        InitDelivery(Record(truck, after + 1), settings, job);

        jobs[plan.n] = job;
        plan.s[plan.n++] = { dest, after + 1, amount };
        room  -= amount;
        extra += amount;
        last   = dest;
    }
    if (plan.n < 2) return "nothing inserted";

    float newLoad = (firstShare + extra) / cap;
    if (newLoad > 1.0f) newLoad = 1.0f;
    float unitCap = UnitCapacity(truck, res);
    rec0 = Record(truck, 0);
    // The dispatch registered the trip already (FUN_14044dd60 into +0x9D0):
    // the source gives out the bigger load, each destination its share.
    AddReserved(source, B_RESERVED_B, res, -unitCap * (newLoad - load));
    Set<float>(rec0, REC_LOAD, newLoad);

    EnterCriticalSection(&g_lock);
    g_lplans[truck] = plan;
    CorrectReserved(truck, plan, B_RESERVED_B, unitCap);
    LeaveCriticalSection(&g_lock);
    for (int i = 1; i < plan.n; ++i) g_jobUpdate(world, office, jobs[i]);

    if (cfg.log) {
        char line[512];
        int k = _snprintf_s(line, sizeof(line), _TRUNCATE,
                            "EfficientLogistics  [logistics] truck %p: load %.1f of %.1f (was %.1f), destinations",
                            truck, firstShare + extra, cap, firstShare);
        for (int i = 0; i < plan.n && k > 0; ++i)
            k += _snprintf_s(line + k, sizeof(line) - k, _TRUNCATE, " %p=%.1f", plan.s[i].site, plan.s[i].amount);
        Logf("%s", line);
    }
    return 0;
}

static unsigned long long HookLogDispatch(BYTE* world, BYTE* truck, BYTE* office)
{
    if (truck) {
        EnterCriticalSection(&g_lock);
        g_lplans.erase(truck);
        LeaveCriticalSection(&g_lock);
    }
    unsigned long long r = g_logDispatch(world, truck, office);
    if ((r & 0xFF) && truck && office) {
        const char* why = ExtendLogistics(world, truck, office);
        if (why && cfg.log) {
            float load = Count(truck, V_RECORDS, REC_SIZE) ? Get<float>(Record(truck, 0), REC_LOAD) : -1.0f;
            Logf("EfficientLogistics  [logistics] truck %p: one destination %p (%s); load %.2f", truck,
                 Count(truck, V_STOPS, 8) > 1 ? Stop(truck, 1) : (BYTE*)0, why, load);
        }
    }
    return r;
}

// ---------------------------------------------------------------- patching
static BYTE* FindUnique(const short* sig, size_t n)
{
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(g_exeBase + ((IMAGE_DOS_HEADER*)g_exeBase)->e_lfanew);
    IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    BYTE* found = 0;
    int hits = 0;
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++s) {
        if (memcmp(s->Name, ".text", 5) != 0) continue;
        BYTE* p   = g_exeBase + s->VirtualAddress;
        BYTE* end = p + s->Misc.VirtualSize - n;
        for (; p <= end; ++p) {
            if (p[0] != (BYTE)sig[0]) continue;
            size_t k = 1;
            while (k < n && (sig[k] < 0 || p[k] == (BYTE)sig[k])) ++k;
            if (k == n) { found = p; ++hits; }
        }
    }
    return hits == 1 ? found : 0;
}

// Verified callers in the Steam x64 1.2.0.9 executable.
static constexpr unsigned dispatchCalls[]{0x16138f, 0x161b9b, 0x1f3bb3};
static constexpr unsigned transitCalls[]{0x16ca59};
static constexpr unsigned logisticsCalls[]{0x1fff7d, 0x1fffc8};
static constexpr unsigned registerACalls[]{0x15496e};
static constexpr unsigned registerBCalls[]{0x154ace};
static constexpr unsigned refreshLoadCalls[]{0x6d16d5};
static constexpr unsigned roadTransferCalls[]{0x6ce523, 0x6deee7};

struct CallPatch {
    BYTE* site;
    BYTE* target;
    INT32 replacement;
    DWORD protection;
};

template<size_t Count>
static void Prepare(CallPatch* patches, const unsigned (&sites)[Count], BYTE* target, BYTE* stub)
{
    for (size_t i = 0; i < Count; ++i) {
        BYTE* site = g_exeBase + sites[i];
        patches[i] = {site, target, static_cast<INT32>(stub - (site + 5)), 0};
    }
}

// jmp [rip+0]; dq fn
static void WriteJump(BYTE* stub, void* fn)
{
    stub[0] = 0xFF;
    stub[1] = 0x25;
    Set<INT32>(stub, 2, 0);
    Set<void*>(stub, 6, fn);
    FlushInstructionCache(GetCurrentProcess(), stub, 14);
}

template<size_t Count>
static bool Redirect(CallPatch (&patches)[Count])
{
    for (const auto& patch : patches) {
        if (patch.site[0] != 0xE8 || patch.site + 5 + Get<INT32>(patch.site, 1) != patch.target) {
            Logf("EfficientLogistics  call +%06llX no longer points to its stock target",
                 static_cast<unsigned long long>(patch.site - g_exeBase));
            return false;
        }
    }
    size_t writable = 0;
    while (writable < Count) {
        auto& patch = patches[writable];
        if (!VirtualProtect(patch.site, 5, PAGE_EXECUTE_READWRITE, &patch.protection)) break;
        ++writable;
    }
    const bool ready = writable == Count;
    if (ready) {
        for (const auto& patch : patches) {
            Set<INT32>(patch.site, 1, patch.replacement);
            FlushInstructionCache(GetCurrentProcess(), patch.site, 5);
        }
    }
    while (writable) {
        const auto& patch = patches[--writable];
        DWORD ignored;
        VirtualProtect(patch.site, 5, patch.protection, &ignored);
    }
    return ready;
}

extern "C" __declspec(dllexport) const char TsmPluginTargetVersion[] = "0.4.6";

extern "C" __declspec(dllexport) unsigned TsmPluginApiVersion(void)
{
    return TSM_API_VERSION;
}

// "0,5" works too.
static float ConfigFloat(const char* key, float fallback, float lo, float hi)
{
    char s[32];
    if (!H->configString(CL_INI, "efficientlogistics", key, s, sizeof(s), "") || !s[0]) return fallback;
    for (char* q = s; *q; ++q) if (*q == ',') *q = '.';
    float v = (float)atof(s);
    return v < lo ? lo : v > hi ? hi : v;
}

extern "C" __declspec(dllexport) int TsmPluginInit(const TsmHost* host, TsmPluginInfo* info)
{
    TsmBind(host);
    info->name    = "Efficient Logistics";
    info->version = CL_VERSION;

    if (!H->configInt(CL_INI, "efficientlogistics", "enabled", 1)) {
        Logf("EfficientLogistics  disabled in ini");
        return 1;
    }
    cfg.maxExtra = H->configInt(CL_INI, "efficientlogistics", "max_extra_sites", 3);
    if (cfg.maxExtra < 0) cfg.maxExtra = 0;
    if (cfg.maxExtra > MAX_EXTRA) cfg.maxExtra = MAX_EXTRA;
    if (cfg.maxExtra == 0) return 1;
    cfg.maxDistance = (float)H->configInt(CL_INI, "efficientlogistics", "max_distance_m", 0);
    cfg.minExtra    = ConfigFloat("min_extra_t", 0.1f, 0.01f, 100.0f);
    cfg.log         = H->configInt(CL_INI, "efficientlogistics", "log", 0);
    cfg.clearRest   = H->configInt(CL_INI, "efficientlogistics", "clear_rest", 1);
    cfg.traceOthers = H->configInt(CL_INI, "efficientlogistics", "trace_others", 0);
    cfg.logistics   = H->configInt(CL_INI, "efficientlogistics", "logistics", 1);
    cfg.mixedCargo  = H->configInt(CL_INI, "efficientlogistics", "mixed_cargo", 1);
    cfg.margin      = ConfigFloat("load_margin_t", 0.2f, 0.0f, 1.0f);
    Logf("EfficientLogistics  v%s init: up to %d extra sites, max distance %.0f m, min %.2f t, margin %.2f t",
         CL_VERSION, cfg.maxExtra, cfg.maxDistance, cfg.minExtra, cfg.margin);
    return 0;
}

static bool InstallReservations(BYTE* page)
{
    BYTE* ra = FindUnique(SIG(SIG_REGISTER_A));
    BYTE* rb = FindUnique(SIG(SIG_REGISTER_B));
    if (!ra || !rb) {
        Logf("EfficientLogistics  cargo reservation anchors differ");
        return false;
    }
    g_registerA = (FnRegister)ra;
    g_registerB = (FnRegister)rb;
    WriteJump(page + 0x60, (void*)HookRegisterA);
    WriteJump(page + 0x80, (void*)HookRegisterB);
    CallPatch reservations[2 * REGISTER_CALLS];
    Prepare(reservations, registerACalls, ra, page + 0x60);
    Prepare(reservations + REGISTER_CALLS, registerBCalls, rb, page + 0x80);
    return Redirect(reservations);
}

static void InstallMixedCargo(BYTE* page)
{
    BYTE* reserve = g_exeBase + 0x0c9690;
    BYTE* refresh = g_exeBase + 0x6e4240;
    BYTE* transfer = g_exeBase + 0x6bdd00;
    static constexpr BYTE reserveEntry[]{0x48,0x83,0xec,0x28,0x4c,0x8b,0x51,0x10,
                                         0x4c,0x8b,0xc9,0x4c,0x8b,0x41,0x08};
    static constexpr BYTE refreshEntry[]{0x41,0x56,0x48,0x83,0xec,0x60,0x48,0x8b,0x81,
                                         0xf8,0x04,0x00,0x00,0x4c,0x8b,0xf1};
    static constexpr BYTE transferEntry[]{0x48,0x8b,0xc4,0x44,0x88,0x48,0x20,0x4c,0x89,0x40,0x18,
                                          0x48,0x89,0x50,0x10,0x48,0x89,0x48,0x08};
    if (memcmp(reserve, reserveEntry, sizeof(reserveEntry)) == 0 &&
        memcmp(refresh, refreshEntry, sizeof(refreshEntry)) == 0 &&
        memcmp(transfer, transferEntry, sizeof(transferEntry)) == 0) {
        g_reserveFilter = (FnReserveFilter)reserve;
        g_refreshLoad = (FnRefreshLoad)refresh;
        g_transfer = (FnTransfer)transfer;
        g_world = g_exeBase + 0xa1ef20;
        WriteJump(page + 0xa0, (void*)HookRefreshLoad);
        WriteJump(page + 0xc0, (void*)HookTransfer);
        CallPatch mixed[1 + sizeof(roadTransferCalls) / sizeof(*roadTransferCalls)];
        Prepare(mixed, refreshLoadCalls, refresh, page + 0xa0);
        Prepare(mixed + 1, roadTransferCalls, transfer, page + 0xc0);
        g_mixedHooks = Redirect(mixed);
    }
    Logf("EfficientLogistics  [mixed] cargo hooks %s", g_mixedHooks ? "ready" : "unavailable");
    if (!g_mixedHooks) return;

    BYTE* source = g_exeBase + 0x16e290;
    BYTE* stock = g_exeBase + 0x16a490;
    static constexpr BYTE sourceEntry[]{0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,
                                        0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20};
    static constexpr BYTE stockEntry[]{0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x60,
                                       0x49,0x8b,0xc0,0x48,0x8b,0xda,0x48,0x8b,0xf9};
    if (memcmp(source, sourceEntry, sizeof(sourceEntry)) == 0 &&
        memcmp(stock, stockEntry, sizeof(stockEntry)) == 0) {
        g_constructionSource = (FnConstructionSource)source;
        g_constructionStock = (FnConstructionStock)stock;
    }
    Logf("EfficientLogistics  [construction mixed] %s",
         g_constructionSource ? "ready" : "source anchors differ");
}

extern "C" __declspec(dllexport) int TsmPluginStart(void)
{
    // The signatures identify code, but the object layouts are specific to this build.
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(g_exeBase);
    const auto* image = reinterpret_cast<const IMAGE_NT_HEADERS64*>(g_exeBase + dos->e_lfanew);
    if (image->FileHeader.TimeDateStamp != 0x6b05a574 || image->OptionalHeader.SizeOfImage != 0xae9000) {
        Logf("EfficientLogistics  only supports the Steam x64 build of 1.2.0.9");
        return 1;
    }
    // Everything is found and counted before a byte is patched.
    BYTE* dispatch = FindUnique(SIG(SIG_DISPATCH));
    BYTE* transit  = FindUnique(SIG(SIG_TRANSIT));
    BYTE* need     = FindUnique(SIG(SIG_NEED));
    BYTE* capacity = FindUnique(SIG(SIG_CAPACITY));
    BYTE* insert   = FindUnique(SIG(SIG_INSERT_STOP));
    BYTE* discard  = FindUnique(SIG(SIG_DISCARD));
    if (!dispatch || !transit || !need || !capacity || !insert || !discard) {
        Logf("EfficientLogistics  not found:%s%s%s%s%s%s - nothing hooked", dispatch ? "" : " dispatch",
             transit ? "" : " transit", need ? "" : " need", capacity ? "" : " capacity", insert ? "" : " insert stop",
             discard ? "" : " discard");
        return 1;
    }
    BYTE* page = AllocNear(dispatch, 0x1000);
    if (!page) { Logf("EfficientLogistics  no memory next to the game - nothing hooked"); return 1; }

    g_dispatch   = (FnDispatch)dispatch;
    g_transit    = (FnTransit)transit;
    g_need       = (FnNeed)need;
    g_capacity   = (FnCapacity)capacity;
    g_insertStop = (FnInsertStop)insert;
    g_discard    = (FnDiscard)discard;
    WriteJump(page + 0x00, (void*)HookDispatch);
    WriteJump(page + 0x20, (void*)HookTransit);
    CallPatch construction[DISPATCH_CALLS + TRANSIT_CALLS];
    Prepare(construction, dispatchCalls, dispatch, page + 0x00);
    Prepare(construction + DISPATCH_CALLS, transitCalls, transit, page + 0x20);
    if (!Redirect(construction)) {
        Logf("EfficientLogistics  construction hooks refused");
        // AllocNear memory is never freed (see tesmio_api.h).
        return 1;
    }
    if (cfg.traceOthers) {
        static const BYTE expect[16] = { 0x48,0x89,0x54,0x24,0x10, 0x55, 0x56, 0x57, 0x41,0x54, 0x41,0x55, 0x41,0x56, 0x41,0x57 };
        void* tramp = 0;
        if (InstallInlineHook(insert, (void*)HookInsertStop, &tramp, expect, 16, "EfficientLogistics insert stop")) {
            g_insertTramp = (FnInsertStop)tramp;
            g_insertStop  = g_insertTramp;
            Logf("EfficientLogistics  [trace] other vehicles' stops are logged");
        } else Logf("EfficientLogistics  [trace] insert stop hook refused");
    }
    if (InstallReservations(page)) {
        InstallMixedCargo(page);
        if (cfg.logistics) {
            BYTE* ld = FindUnique(SIG(SIG_LOG_DISPATCH));
            BYTE* acc = FindUnique(SIG(SIG_ACCEPT));
            BYTE* upd = FindUnique(SIG(SIG_JOB_UPDATE));
            BYTE* cs = FindUnique(SIG(SIG_COPY_SETTINGS));
            if (!ld || !acc || !upd || !cs) {
                Logf("EfficientLogistics  distribution anchors differ; distribution left disabled");
            } else {
                g_logDispatch = (FnLogDispatch)ld;
                g_accept = (FnAccept)acc;
                g_jobUpdate = (FnJobUpdate)upd;
                g_copySettings = (FnCopySettings)cs;
                WriteJump(page + 0x40, (void*)HookLogDispatch);
                CallPatch distribution[LOG_DISPATCH_CALLS];
                Prepare(distribution, logisticsCalls, ld, page + 0x40);
                const bool ready = Redirect(distribution);
                Logf("EfficientLogistics  [logistics] dispatch +%06llX: %s",
                     (unsigned long long)(ld - g_exeBase), ready ? "hooked" : "refused");
            }
        }
    }
    Logf("EfficientLogistics  dispatch +%06llX, transit +%06llX, need +%06llX, capacity +%06llX, insert stop +%06llX: hooked",
         (unsigned long long)(dispatch - g_exeBase), (unsigned long long)(transit - g_exeBase),
         (unsigned long long)(need - g_exeBase), (unsigned long long)(capacity - g_exeBase),
         (unsigned long long)(insert - g_exeBase));
    return 0;
}
