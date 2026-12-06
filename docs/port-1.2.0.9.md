# Steam x64 1.2.0.9 port

The plugin checks PE timestamp `0x6b05a574` and image size `0xae9000` before using the object layout. Each native function has a unique signature. Call instructions are checked against their expected targets before a hook group is applied. If the construction group is unavailable, the plugin unloads. If the distribution group is unavailable, construction remains available.

| Operation | RVA |
| --- | --- |
| Construction dispatch | `0x169440` |
| Construction in-transit amount | `0x16cad0` |
| Construction demand | `0x16cdd0` |
| Construction office's source and stock check | `0x16e290`, `0x16a490` |
| Capacity, stop insertion, discard cargo | `0x6f1e00`, `0x6afac0`, `0x6f2f30` |
| Road distribution dispatch, acceptance, job refresh | `0x200000`, `0x1f8c20`, `0x1ff690` |
| Road cargo rebuild wrappers | `0x44e660`, `0x44e690` |
| Distribution settings copy | `0x1fba40` |
| Stop filter vector growth | `0x0c9690` |
| Road arrival load refresh and cargo transfer | `0x6e4240`, `0x6bdd00` |

The vehicle type pointer moved to `vehicle+0x1748`, cargo class and capacity to `type+0x8650` and `type+0x8654`, and the building type ID to `type+0x368`. The workers and special-resource pointers are now at `world+0xc368` and `world+0xc458`.

The native arrival refresh reads a single resource and the next destination's reservation vector at `building+0x9d0`. Mixed trips skip that refresh at the pickup and use the manifest prepared by dispatch. Ordinary trips use the native refresh.

## Mixed cargo

The planner preserves the first delivery and combines eligible jobs from the same source. It divides each amount by that resource's full-truck capacity to account for how much cargo space the shipment uses. It prefers a destination already on the trip, then the nearest eligible destination. The unload filter at each destination lists the resources assigned to it.

Each mixed pickup filter entry carries a resource pointer, a signed amount at `+0x08` and a tag at `+0x0c`. The game's save writer persists both fields in `vehicles.bin`. The road transfer hook presents one entry at a time and adds the remaining amount, as a capacity fraction, to the stock loading progress at `vehicle+0x560`. Once the native transfer finishes that resource, the hook negates its amount. That records progress through a partial pickup even across a reload. The game still controls the actual movement of goods and applies the destination filters at unload.

The per-tick reservation rebuild uses the plan and current cargo on mixed trips. At the pickup it reserves the outstanding amount against the source. After pickup it reserves the amount actually on board at each remaining destination.

On construction trips, the office's configured material source must match the truck's pickup. The planner uses actual worksite needs after in-transit cargo, prefers the original site, and can add other sites assigned to the office. Tagged unload entries record the material assigned to each site and the amount counted in transit. Each unload uses the game's construction transfer for that material, and its completion is recorded in the filter so it survives a save and reload.

## Route checks

`tests/routing.cpp` exercises construction and distribution schedule expansion, mixed cargo with different capacity factors, two deliveries at one stop, delivery at a second stop, and a source shortage. Compile it with the MinGW-w64 compiler and run the resulting Windows executable.

```sh
mkdir -p build
x86_64-w64-mingw32-g++ -std=c++17 -O2 -static -o build/test-routing.exe tests/routing.cpp -luser32 -lshlwapi
```

In a copied republic on 1.2.0.9, a covered truck was dispatched to collect food, clothes and electronics from customs for one warehouse. Saving before pickup and reopening the save preserved the manifest. The truck departed customs with 5.099 t of food, 0.950 t of clothes and 0.224 t of electronics. The warehouse received all three resources, and the truck returned empty.

A construction flatbed collected 10.929 t of steel and 3.541 t of prefab panels from the same customs house. The power plant credited both materials, and the truck left the worksite empty.
