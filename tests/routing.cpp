#include "../src/efficientlogistics.cpp"

#include <cassert>
#include <cstdio>

namespace {
BYTE world[W_SPECIAL + sizeof(void*)];
BYTE vehicle[V_TYPE + sizeof(void*)];
BYTE vehicleType[T_CAPACITY + sizeof(float)];
BYTE resource[R_UNIT + 3 * 0x20];
BYTE source[B_RESERVED_B + 24];
BYTE first[B_RESERVED_B + 24];
BYTE second[B_RESERVED_B + 24];
BYTE office[B_OFFICE_SITES + 24];
BYTE officeType[0x370];

BYTE* stops[8];
BYTE recordStorage[sizeof(stops) / sizeof(*stops) * REC_SIZE];

template<class T, size_t Capacity>
void setVector(BYTE* object, size_t offset, T (&storage)[Capacity], size_t count)
{
    assert(count <= Capacity);
    Set<T*>(object, offset, storage);
    Set<T*>(object, offset + 8, storage + count);
    Set<T*>(object, offset + 16, storage + Capacity);
}

void setupTruck()
{
    memset(recordStorage, 0, sizeof(recordStorage));
    stops[0] = source;
    stops[1] = first;
    stops[2] = office;
    setVector(vehicle, V_STOPS, stops, 3);
    setVector(vehicle, V_RECORDS, recordStorage, 3 * REC_SIZE);
    Set<BYTE*>(vehicle, V_TYPE, vehicleType);
    Set<float>(recordStorage, REC_LOAD, 0.25f);
}

bool nearlyEqual(float actual, float expected) { return fabsf(actual - expected) < 0.002f; }

char insertStop(BYTE* truck, BYTE* building, int after, char)
{
    const size_t length = Count(truck, V_STOPS, sizeof(void*));
    const size_t index = static_cast<size_t>(after) + 1;
    assert(length < sizeof(stops) / sizeof(*stops) && index <= length);
    memmove(stops + index + 1, stops + index, (length - index) * sizeof(void*));
    stops[index] = building;
    memmove(Record(truck, index + 1), Record(truck, index), (length - index) * REC_SIZE);
    memset(Record(truck, index), 0, REC_SIZE);
    setVector(truck, V_STOPS, stops, length + 1);
    setVector(truck, V_RECORDS, recordStorage, (length + 1) * REC_SIZE);
    return 1;
}

void checkRoute(float load)
{
    assert(Count(vehicle, V_STOPS, sizeof(void*)) == 4);
    assert(Stop(vehicle, 0) == source && Stop(vehicle, 1) == first);
    assert(Stop(vehicle, 2) == second && Stop(vehicle, 3) == office);
    assert(Record(vehicle, 2)[REC_UNLOAD_ON] == 1 && nearlyEqual(Get<float>(Record(vehicle, 0), REC_LOAD), load));
}

void construction()
{
    setupTruck();
    BYTE job[0x40]{};
    Set<BYTE*>(job, J_TRUCK, vehicle);
    Set<BYTE*>(job, J_SITE, first);
    Set<BYTE*>(job, J_SOURCE, source);
    Set<BYTE*>(job, J_RESOURCE, resource);
    BYTE* work[] = {first, second};
    setVector(office, B_OFFICE_SITES, work, 2);
    g_need = [](BYTE*, BYTE* site, BYTE*, char, float*) { return site == second ? 7.0f : 0.0f; };
    g_transit = [](BYTE*, BYTE*, BYTE*, BYTE*, char) { return 20.0f; };
    assert(Extend(world, job, office) == nullptr);
    checkRoute(12.0f / 20.0f);
    assert(nearlyEqual(HookTransit(world, resource, vehicle, first, 0), 5.0f));
    assert(nearlyEqual(HookTransit(world, resource, vehicle, second, 0), 7.0f));
}

struct Cargo {
    BYTE* resource;
    float amount;
    float spare;
};
static_assert(sizeof(Cargo) == 16);

void distribution()
{
    setupTruck();
    Set<BYTE*>(office, 0x318, officeType);
    Set<int>(officeType, 0x368, TYPE_SUPPLY_BASE);
    Set<int>(vehicleType, T_CLASS, 1);
    Set<float>(vehicleType, T_CAPACITY, 20.0f);
    Set<float>(resource, R_UNIT + 0x20, 1.0f);
    BYTE job[0x80]{};
    Set<BYTE*>(job, LJ_RESOURCE, resource);
    Set<BYTE*>(job, LJ_SOURCE, source);
    Set<BYTE*>(job, LJ_DEST, second);
    Set<double>(job, LJ_ROOM, 7.05);
    setVector(office, B_JOBS, job, sizeof(job));
    Cargo filter[] = {{resource, 0.0f, 0.0f}};
    setVector(Record(vehicle, 0), REC_FILTER, filter, 1);
    setVector(Record(vehicle, 1), 0xD0, filter, 1);
    Record(vehicle, 0)[REC_LOAD_ON] = 1;
    Record(vehicle, 1)[REC_UNLOAD_ON] = 1;
    Cargo sourceReserve[] = {{resource, -5.0f, 0.0f}};
    Cargo firstReserve[] = {{resource, 20.0f, 0.0f}};
    Cargo secondReserve[] = {{resource, 0.0f, 0.0f}};
    setVector(source, B_RESERVED_B, sourceReserve, 1);
    setVector(first, B_RESERVED_B, firstReserve, 1);
    setVector(second, B_RESERVED_B, secondReserve, 1);
    g_accept = [](BYTE*, BYTE*, BYTE*, BYTE*) -> char { return 1; };
    g_jobUpdate = [](BYTE*, BYTE*, BYTE*) {};
    assert(ExtendLogistics(world, vehicle, office) == nullptr);
    checkRoute(12.0f / 20.0f);
    assert(nearlyEqual(sourceReserve[0].amount, -12.0f));
    assert(nearlyEqual(firstReserve[0].amount, 5.0f));
    assert(nearlyEqual(secondReserve[0].amount, 7.0f));
}

void mixedDistribution()
{
    setupTruck();
    BYTE other[sizeof(resource)]{};
    BYTE last[sizeof(resource)]{};
    for (BYTE* material : {resource, other, last}) Set(material, R_UNIT + 0x20, 1.0f);
    Set(last, R_UNIT + 0x20, 0.5f);
    CargoFilter load[3] = {{resource, 0.0f, 0}};
    CargoFilter firstDelivery[2] = {{resource, 0.0f, 0}};
    Cargo cargo[] = {{resource, 0.0f, 1.0f}, {other, 0.0f, 1.0f}, {last, 0.0f, 1.0f}};
    setVector(vehicle, V_CARGO, cargo, 3);
    setVector(Record(vehicle, 0), REC_FILTER, load, 1);
    setVector(Record(vehicle, 1), REC_UNLOAD_FILTER, firstDelivery, 1);
    Record(vehicle, 0)[REC_LOAD_ON] = 1;
    Record(vehicle, 1)[REC_UNLOAD_ON] = 1;
    Set(vehicle, V_STOP_INDEX, 0);
    Set<BYTE*>(vehicle, V_OFFICE, office);

    BYTE jobs[2 * 0x80]{};
    Set<BYTE*>(jobs, LJ_RESOURCE, other);
    Set<BYTE*>(jobs, LJ_DEST, first);
    Set<double>(jobs, LJ_ROOM, 7.05);
    Set<BYTE*>(jobs + 0x80, LJ_RESOURCE, last);
    Set<BYTE*>(jobs + 0x80, LJ_DEST, second);
    Set<double>(jobs + 0x80, LJ_ROOM, 10.05);
    for (size_t i = 0; i < sizeof(jobs); i += 0x80) {
        Set<BYTE*>(jobs + i, LJ_SOURCE, source);
        Set<double>(jobs + i, LJ_AVAILABLE, 50.0);
    }
    setVector(office, B_JOBS, jobs, sizeof(jobs));
    BYTE link[0x18]{};
    BYTE settings[REC_SIZE]{};
    Set<BYTE*>(link, 0x10, settings);
    BYTE* links[] = {link};
    setVector(office, B_LINKS, links, 1);
    g_copySettings = [](BYTE*, BYTE*) {};
    g_reserveFilter = [](BYTE* vec, size_t n) {
        assert((size_t)(Ptr(vec, 16) - Ptr(vec, 8)) >= n * sizeof(CargoFilter));
    };
    g_insertStop = [](BYTE* truck, BYTE* site, int after, char raw) {
        const char inserted = insertStop(truck, site, after, raw);
        static CargoFilter delivery[1];
        setVector(Record(truck, after + 1), REC_UNLOAD_FILTER, delivery, 0);
        return inserted;
    };
    Cargo sourceReserve[] = {{resource, -5.0f, 0.0f}, {other, 0.0f, 0.0f}, {last, 0.0f, 0.0f}};
    Cargo firstReserve[] = {{resource, 20.0f, 0.0f}, {other, 0.0f, 0.0f}};
    Cargo secondReserve[] = {{last, 0.0f, 0.0f}};
    setVector(source, B_RESERVED_B, sourceReserve, 3);
    setVector(first, B_RESERVED_B, firstReserve, 2);
    setVector(second, B_RESERVED_B, secondReserve, 1);
    cfg.mixedCargo = 1;
    g_mixedHooks = true;
    assert(ExtendLogistics(world, vehicle, office) == nullptr);
    checkRoute(1.0f);
    assert(MixedLoadRecord(vehicle) == Record(vehicle, 0));
    assert(nearlyEqual(load[0].amount, 5.0f));
    assert(nearlyEqual(load[1].amount, 7.0f));
    assert(nearlyEqual(load[2].amount, 4.0f));
    assert(firstDelivery[1].resource == other);
    assert(FilterHas(Record(vehicle, 2), REC_UNLOAD_FILTER, last));
    assert(nearlyEqual(sourceReserve[1].amount, -7.0f));
    assert(nearlyEqual(sourceReserve[2].amount, -4.0f));
    assert(nearlyEqual(firstReserve[0].amount, 5.0f));
    assert(nearlyEqual(firstReserve[1].amount, 7.0f));
    assert(nearlyEqual(secondReserve[0].amount, 4.0f));

    Set<BYTE*>(vehicle, V_SERVICE, source);
    Set(vehicle, V_TRANSFER_PHASE, 1);
    g_transfer = [](BYTE* truck, BYTE*, BYTE*, char, char, char, char, char) -> char {
        BYTE* rec = Record(truck, 0);
        assert(Count(rec, REC_FILTER, sizeof(CargoFilter)) == 1);
        assert(Get<int>(truck, V_TRANSFER_PHASE) == 1);
        const auto entry = ReadFilter(rec, REC_FILTER, 0);
        for (size_t i = 0; i < Count(truck, V_CARGO, sizeof(Cargo)); ++i) {
            auto* cargo = reinterpret_cast<Cargo*>(Item(truck, V_CARGO, sizeof(Cargo), i));
            if (cargo->resource != entry.resource) continue;
            const float previous = Get<float>(truck, V_LOADED);
            const float capacity = UnitCapacity(truck, entry.resource);
            const float wanted = (Get<float>(rec, REC_LOAD) - previous) * capacity;
            // The second good runs short at the source.
            const float picked = i == 1 ? std::min(wanted, 3.0f) : wanted;
            cargo->amount += picked;
            Set(truck, V_LOADED, previous + picked / capacity);
            Set(truck, V_TRANSFER_PHASE, 2);
            return 1;
        }
        assert(false);
        return 1;
    };
    assert(!HookTransfer(vehicle, nullptr, nullptr, 0, 0, 0, 0, 0));
    assert(!HookTransfer(vehicle, nullptr, nullptr, 0, 0, 0, 0, 0));
    assert(HookTransfer(vehicle, nullptr, nullptr, 0, 0, 0, 0, 0));
    assert(nearlyEqual(cargo[0].amount, 5.0f));
    assert(nearlyEqual(cargo[1].amount, 3.0f));
    assert(nearlyEqual(cargo[2].amount, 4.0f));
    assert(load[0].amount < 0.0f && load[1].amount < 0.0f && load[2].amount < 0.0f);
    // Reservation vectors are reset before each native rebuild.
    firstReserve[0].amount = firstReserve[1].amount = secondReserve[0].amount = 0.0f;
    Set(vehicle, V_STOP_INDEX, 1);
    RegisterMixed(vehicle, Record(vehicle, 0), B_RESERVED_B);
    assert(nearlyEqual(firstReserve[0].amount, 5.0f));
    assert(nearlyEqual(firstReserve[1].amount, 3.0f));
    assert(nearlyEqual(secondReserve[0].amount, 4.0f));

    // Exiting pickup when all entries are already negative must still mark phase complete.
    Set(vehicle, V_STOP_INDEX, 0);
    Set(vehicle, V_TRANSFER_PHASE, 1);
    assert(HookTransfer(vehicle, nullptr, nullptr, 0, 0, 0, 0, 0));
    assert(Get<int>(vehicle, V_TRANSFER_PHASE) == 2);
}

void mixedDistributionSharedResourceAndRefresh()
{
    setupTruck();
    Set<BYTE*>(office, 0x318, officeType);
    Set<int>(officeType, 0x368, TYPE_SUPPLY_BASE);
    Set<int>(vehicleType, T_CLASS, 1);
    Set<float>(vehicleType, T_CAPACITY, 20.0f);
    BYTE other[sizeof(resource)]{};
    Set(resource, R_UNIT + 0x20, 1.0f);
    Set(other, R_UNIT + 0x20, 1.0f);
    CargoFilter load[3] = {{resource, 0.0f, 0}};
    CargoFilter firstDelivery[2] = {{resource, 0.0f, 0}};
    Cargo cargo[] = {{resource, 0.0f, 1.0f}, {other, 0.0f, 1.0f}};
    setVector(vehicle, V_CARGO, cargo, 2);
    setVector(Record(vehicle, 0), REC_FILTER, load, 1);
    setVector(Record(vehicle, 1), REC_UNLOAD_FILTER, firstDelivery, 1);
    Record(vehicle, 0)[REC_LOAD_ON] = 1;
    Record(vehicle, 1)[REC_UNLOAD_ON] = 1;
    Set(vehicle, V_STOP_INDEX, 0);
    Set<BYTE*>(vehicle, V_OFFICE, office);

    // first wants primary (5 t, already dispatched) + other (2 t); second wants primary (8 t).
    BYTE jobs[2 * 0x80]{};
    Set<BYTE*>(jobs, LJ_RESOURCE, other);
    Set<BYTE*>(jobs, LJ_DEST, first);
    Set<double>(jobs, LJ_ROOM, 2.05);
    Set<BYTE*>(jobs + 0x80, LJ_RESOURCE, resource);
    Set<BYTE*>(jobs + 0x80, LJ_DEST, second);
    Set<double>(jobs + 0x80, LJ_ROOM, 8.05);
    for (size_t i = 0; i < sizeof(jobs); i += 0x80) {
        Set<BYTE*>(jobs + i, LJ_SOURCE, source);
        Set<double>(jobs + i, LJ_AVAILABLE, 50.0);
    }
    setVector(office, B_JOBS, jobs, sizeof(jobs));
    BYTE link[0x18]{};
    BYTE settings[REC_SIZE]{};
    Set<BYTE*>(link, 0x10, settings);
    BYTE* links[] = {link};
    setVector(office, B_LINKS, links, 1);
    g_copySettings = [](BYTE*, BYTE*) {};
    g_accept = [](BYTE*, BYTE*, BYTE*, BYTE*) -> char { return 1; };
    static int refreshedJobs = 0;
    refreshedJobs = 0;
    g_jobUpdate = [](BYTE*, BYTE*, BYTE*) { ++refreshedJobs; };
    g_insertStop = [](BYTE* truck, BYTE* site, int after, char raw) {
        const char inserted = insertStop(truck, site, after, raw);
        static CargoFilter delivery[2];
        setVector(Record(truck, after + 1), REC_UNLOAD_FILTER, delivery, 0);
        return inserted;
    };
    Cargo sourceReserve[] = {{resource, -5.0f, 0.0f}, {other, 0.0f, 0.0f}};
    Cargo firstReserve[] = {{resource, 20.0f, 0.0f}, {other, 0.0f, 0.0f}};
    Cargo secondReserve[] = {{resource, 0.0f, 0.0f}};
    setVector(source, B_RESERVED_B, sourceReserve, 2);
    setVector(first, B_RESERVED_B, firstReserve, 2);
    setVector(second, B_RESERVED_B, secondReserve, 1);
    cfg.mixedCargo = 1;
    g_mixedHooks = true;
    assert(ExtendLogistics(world, vehicle, office) == nullptr);
    // Both added jobs must be refreshed, not just the last one.
    assert(refreshedJobs == 2);
    checkRoute(15.0f / 20.0f);
    assert(nearlyEqual(load[0].amount, 13.0f));
    assert(nearlyEqual(load[1].amount, 2.0f));
    assert(nearlyEqual(sourceReserve[0].amount, -13.0f));
    assert(nearlyEqual(sourceReserve[1].amount, -2.0f));
    assert(nearlyEqual(firstReserve[0].amount, 5.0f));
    assert(nearlyEqual(firstReserve[1].amount, 2.0f));
    assert(nearlyEqual(secondReserve[0].amount, 8.0f));

    // Partial pickup (only 7 t of resource loaded) splits 5 t to first and 2 t to second.
    firstReserve[0].amount = firstReserve[1].amount = secondReserve[0].amount = 0.0f;
    cargo[0].amount = 7.0f;
    cargo[1].amount = 2.0f;
    Set(vehicle, V_STOP_INDEX, 1);
    RegisterMixed(vehicle, Record(vehicle, 0), B_RESERVED_B);
    assert(nearlyEqual(firstReserve[0].amount, 5.0f));
    assert(nearlyEqual(firstReserve[1].amount, 2.0f));
    assert(nearlyEqual(secondReserve[0].amount, 2.0f));
}

BYTE constructionSteel[sizeof(resource)];
BYTE* steelSource;
BYTE* steelSite;

void mixedConstruction()
{
    for (BYTE* plannedSite : {first, second}) {
        setupTruck();
        Set<int>(officeType, 0x368, TYPE_CONSTRUCTION_OFFICE);
        Set<BYTE*>(office, 0x318, officeType);
        Set<BYTE*>(vehicle, V_OFFICE, office);
        Set(vehicle, V_STOP_INDEX, 0);
        Set<float>(vehicleType, T_CAPACITY, 17.0f);
        Set<float>(resource, R_UNIT + 0x20, 0.9f);
        Set<float>(constructionSteel, R_UNIT + 0x20, 1.0f);
        Set<float>(Record(vehicle, 0), REC_LOAD, 3.497f / 15.3f);

        CargoFilter pickup[2]{{resource, 0, 0}};
        CargoFilter delivery[2]{{resource, 0, 0}};
        Cargo cargo[]{{resource, 0, 1}, {constructionSteel, 0, 1}};
        setVector(vehicle, V_CARGO, cargo, 2);
        setVector(Record(vehicle, 0), REC_FILTER, pickup, 1);
        setVector(Record(vehicle, 1), REC_UNLOAD_FILTER, delivery, 1);
        Record(vehicle, 0)[REC_LOAD_ON] = 1;
        Record(vehicle, 1)[REC_UNLOAD_ON] = 1;
        BYTE* work[]{first, second};
        setVector(office, B_OFFICE_SITES, work, 2);
        BYTE job[0x40]{};
        Set<BYTE*>(job, J_TRUCK, vehicle);
        Set<BYTE*>(job, J_SITE, first);
        Set<BYTE*>(job, J_SOURCE, source);
        Set<BYTE*>(job, J_RESOURCE, resource);
        steelSite = plannedSite;
        steelSource = second;
        g_constructionSource = [](BYTE*, BYTE* res, BYTE*, char) { return res == constructionSteel ? steelSource : source; };
        g_constructionStock = [](BYTE*, BYTE*, BYTE*, float) -> char { return 1; };
        g_need = [](BYTE*, BYTE* site, BYTE* res, char, float*) {
            return res == constructionSteel && site == steelSite ? 10.729f : 0.0f;
        };
        g_reserveFilter = [](BYTE* v, size_t n) {
            assert((size_t)(Ptr(v, 16) - Ptr(v, 8)) >= n * sizeof(CargoFilter));
        };
        g_insertStop = insertStop;
        assert(!ExtendConstructionMixed(world, vehicle, office, resource, Get<float>(Record(vehicle, 0), REC_LOAD)));
        steelSource = source;
        g_constructionStock = [](BYTE*, BYTE*, BYTE*, float) -> char { return 0; };
        assert(!ExtendConstructionMixed(world, vehicle, office, resource, Get<float>(Record(vehicle, 0), REC_LOAD)));
        assert(Count(vehicle, V_STOPS, 8) == 3 && pickup[0].tag == 0 && delivery[0].tag == 0);
        g_constructionStock = [](BYTE*, BYTE*, BYTE*, float) -> char { return 1; };
        static CargoFilter addedDelivery[1];
        g_insertStop = [](BYTE* truck, BYTE* site, int after, char raw) {
            const char result = insertStop(truck, site, after, raw);
            setVector(Record(truck, after + 1), REC_UNLOAD_FILTER, addedDelivery, 0);
            return result;
        };
        assert(Extend(world, job, office) == nullptr);
        assert(ConstructionManifest(vehicle) == Record(vehicle, 0));
        assert(nearlyEqual(pickup[0].amount, 3.697f));
        assert(nearlyEqual(pickup[1].amount, 10.929f));
        assert(nearlyEqual(HookTransit(world, resource, vehicle, first, 0), 3.497f));
        assert(nearlyEqual(HookTransit(world, constructionSteel, vehicle, plannedSite, 0), 10.729f));
        assert(HookTransit(world, constructionSteel, vehicle, plannedSite == first ? second : first, 0) == 0);
        assert(Count(vehicle, V_STOPS, 8) == (plannedSite == first ? 3 : 4));
        pickup[1].amount = -pickup[1].amount;
        cargo[0].amount = 3.697f;
        cargo[1].amount = 5.0f;
        assert(nearlyEqual(HookTransit(world, constructionSteel, vehicle, plannedSite, 0), 5.0f));

        g_world = world;
        // The first site can finish another way while a truck is en route.
        g_need = [](BYTE*, BYTE*, BYTE* res, char, float*) {
            return steelSite == second && res == resource ? 0.0f : 20.0f;
        };
        cfg.clearRest = 1;
        g_discard = [](BYTE* truck, char) {
            for (size_t i = 0; i < Count(truck, V_CARGO, sizeof(Cargo)); ++i)
                Set(Item(truck, V_CARGO, sizeof(Cargo), i), 8, 0.0f);
        };
        g_transfer = [](BYTE* truck, BYTE*, BYTE*, char, char, char, char, char) -> char {
            const auto stop = Get<int>(truck, V_STOP_INDEX);
            const auto* rec = Record(truck, stop);
            assert(Count(rec, REC_UNLOAD_FILTER, sizeof(CargoFilter)) == 1);
            const auto filter = ReadFilter(rec, REC_UNLOAD_FILTER, 0);
            assert(Get<int>(truck, V_TRANSFER_PHASE) == 0);
            for (size_t i = 0; i < Count(truck, V_CARGO, sizeof(Cargo)); ++i) {
                BYTE* item = Item(truck, V_CARGO, sizeof(Cargo), i);
                if (Ptr(item, 0) == filter.resource) Set(item, 8, 0.0f);
            }
            Set(truck, V_TRANSFER_PHASE, 2);
            return 1;
        };
        Set<BYTE*>(vehicle, V_SERVICE, first);
        Set(vehicle, V_STOP_INDEX, 1);
        Set(vehicle, V_TRANSFER_PHASE, 0);
        assert(!HookTransfer(vehicle, nullptr, nullptr, 0, 0, 0, 0, 0));
        assert(nearlyEqual(cargo[0].amount, plannedSite == first ? 0.0f : 3.697f));
        assert(nearlyEqual(cargo[1].amount, 5.0f));
        assert(HookTransit(world, resource, vehicle, first, 0) == 0.0f);
        if (plannedSite == second) {
            assert(HookTransfer(vehicle, nullptr, nullptr, 0, 0, 0, 0, 0));
            assert(nearlyEqual(cargo[1].amount, 5.0f));
            Set<BYTE*>(vehicle, V_SERVICE, second);
            Set(vehicle, V_STOP_INDEX, 2);
            Set(vehicle, V_TRANSFER_PHASE, 0);
        }
        assert(!HookTransfer(vehicle, nullptr, nullptr, 0, 0, 0, 0, 0));
        assert(cargo[1].amount == 0.0f);
        assert(HookTransfer(vehicle, nullptr, nullptr, 0, 0, 0, 0, 0));
        assert(CargoTotal(vehicle) == 0.0f);
        assert(HookTransit(world, constructionSteel, vehicle, plannedSite, 0) == 0.0f);
    }
}

void mixedConstructionSharedMaterialAndReturnDiscard()
{
    setupTruck();
    Set<int>(officeType, 0x368, TYPE_CONSTRUCTION_OFFICE);
    Set<BYTE*>(office, 0x318, officeType);
    Set<BYTE*>(vehicle, V_OFFICE, office);
    Set(vehicle, V_STOP_INDEX, 0);
    Set<float>(vehicleType, T_CAPACITY, 20.0f);
    Set<float>(resource, R_UNIT + 0x20, 1.0f);
    Set<float>(constructionSteel, R_UNIT + 0x20, 1.0f);
    Set<float>(Record(vehicle, 0), REC_LOAD, 4.0f / 20.0f);

    CargoFilter pickup[3]{{resource, 0, 0}};
    CargoFilter delivery[3]{{resource, 0, 0}};
    Cargo cargo[]{{resource, 0, 1}, {constructionSteel, 0, 1}};
    setVector(vehicle, V_CARGO, cargo, 2);
    setVector(Record(vehicle, 0), REC_FILTER, pickup, 1);
    setVector(Record(vehicle, 1), REC_UNLOAD_FILTER, delivery, 1);
    Record(vehicle, 0)[REC_LOAD_ON] = 1;
    Record(vehicle, 1)[REC_UNLOAD_ON] = 1;
    BYTE* work[]{first, second};
    setVector(office, B_OFFICE_SITES, work, 2);
    BYTE job[0x40]{};
    Set<BYTE*>(job, J_TRUCK, vehicle);
    Set<BYTE*>(job, J_SITE, first);
    Set<BYTE*>(job, J_SOURCE, source);
    Set<BYTE*>(job, J_RESOURCE, resource);
    g_constructionSource = [](BYTE*, BYTE*, BYTE*, char) { return source; };
    g_constructionStock = [](BYTE*, BYTE*, BYTE*, float) -> char { return 1; };
    // first needs 3 t steel in addition to 4 t resource; second needs 6 t resource.
    g_need = [](BYTE*, BYTE* site, BYTE* res, char, float*) {
        if (site == first && res == constructionSteel) return 3.0f;
        if (site == second && res == resource) return 6.0f;
        return 0.0f;
    };
    static CargoFilter secondDelivery[2];
    g_insertStop = [](BYTE* truck, BYTE* site, int after, char raw) {
        const char result = insertStop(truck, site, after, raw);
        setVector(Record(truck, after + 1), REC_UNLOAD_FILTER, secondDelivery, 0);
        return result;
    };
    assert(Extend(world, job, office) == nullptr);
    assert(Count(vehicle, V_STOPS, 8) == 4);
    assert(nearlyEqual(pickup[0].amount, 10.2f));
    assert(nearlyEqual(pickup[1].amount, 3.2f));
    assert(nearlyEqual(HookTransit(world, resource, vehicle, first, 0), 4.0f));
    assert(nearlyEqual(HookTransit(world, resource, vehicle, second, 0), 6.0f));
    assert(nearlyEqual(HookTransit(world, constructionSteel, vehicle, first, 0), 3.0f));

    // Partial pickup (only 7 t of resource) allocates 4 t to first and 3 t to second.
    pickup[0].amount = -pickup[0].amount;
    cargo[0].amount = 7.0f;
    cargo[1].amount = 3.2f;
    assert(nearlyEqual(HookTransit(world, resource, vehicle, first, 0), 4.0f));
    assert(nearlyEqual(HookTransit(world, resource, vehicle, second, 0), 3.0f));

    // Returning to office with leftover cargo clears it when clearRest is set.
    cfg.clearRest = 1;
    g_discard = [](BYTE* truck, char) {
        for (size_t i = 0; i < Count(truck, V_CARGO, sizeof(Cargo)); ++i)
            Set(Item(truck, V_CARGO, sizeof(Cargo), i), 8, 0.0f);
    };
    Set(vehicle, V_STOP_INDEX, 3);
    assert(HookTransit(world, resource, vehicle, first, 0) == 0.0f);
    assert(CargoTotal(vehicle) == 0.0f);
}
}

int main()
{
    TsmHost host{};
    host.readablePtr = [](const void* pointer, size_t) -> int { return pointer != nullptr; };
    TsmBind(&host);
    cfg.maxExtra = 3;
    cfg.minExtra = 0.1f;
    g_capacity = [](BYTE*, BYTE*, char, char) { return 20.0f; };
    g_insertStop = insertStop;
    construction();
    distribution();
    mixedDistribution();
    mixedDistributionSharedResourceAndRefresh();
    cfg.margin = 0.2f;
    mixedConstruction();
    mixedConstructionSharedMaterialAndReturnDiscard();
    DeleteCriticalSection(&g_lock);
    std::puts("Construction, road distribution and mixed-cargo route fixtures passed.");
}
