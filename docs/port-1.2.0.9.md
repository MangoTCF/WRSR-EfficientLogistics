# Steam x64 1.2.0.9 port

The plugin checks PE timestamp `0x6b05a574` and image size `0xae9000` before using the object layout. Each native function has a unique signature. Call instructions are checked against their expected targets before a hook group is applied. If the construction group is unavailable, the plugin unloads. If the distribution group is unavailable, construction remains available.

| Operation | RVA |
| --- | --- |
| Construction dispatch | `0x169440` |
| Construction in-transit amount | `0x16cad0` |
| Construction demand | `0x16cdd0` |
| Capacity, stop insertion, discard cargo | `0x6f1e00`, `0x6afac0`, `0x6f2f30` |
| Road distribution dispatch, acceptance, job refresh | `0x200000`, `0x1f8c20`, `0x1ff690` |
| Road cargo rebuild wrappers | `0x44e660`, `0x44e690` |
| Distribution settings copy | `0x1fba40` |

The vehicle type pointer moved to `vehicle+0x1748`, cargo class and capacity to `type+0x8650` and `type+0x8654`, and the building type ID to `type+0x368`. The workers and special-resource pointers are now at `world+0xc368` and `world+0xc458`.

The updated port uses the native source top-up routine. The current routine reads the destination's reservation vector at `building+0x9d0`. The original port's top-up hook from the 1.1 game build is absent.

## Route checks

`tests/routing.cpp` exercises schedule expansion and reservations for a 20-tonne truck with two destinations needing 5 and 7 tonnes. Compile it with the MinGW-w64 compiler and run the resulting Windows executable. The fixture substitutes native dispatch callbacks for repeatable assertions.

```sh
mkdir -p build
x86_64-w64-mingw32-g++ -std=c++17 -O2 -static -o build/test-routing.exe tests/routing.cpp -luser32 -lshlwapi
```
