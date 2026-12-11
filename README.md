# Efficient Logistics for TesmioLoader

[Читать по-русски](README_RU.md)

A port of Fantic's Efficient Logistics to the 64-bit Steam build of Workers & Resources: Soviet Republic **1.2.0.9** and **TesmioLoader 0.4.6**. The game chooses the truck and first delivery. Efficient Logistics uses spare space to combine compatible deliveries.

- Covered and open-hull trucks at road distribution and construction offices can pick up several compatible resources at the same stop and deliver them to one or several destinations. A construction flatbed can bring steel and prefab panels together when the office assigns both to the same pickup.
- Both office types can also combine deliveries of one resource to several destinations.

- [Efficient Logistics for TesmioLoader on Steam Workshop](https://steamcommunity.com/sharedfiles/filedetails/?id=3848418665)
- [All MangoTCF TesmioLoader mods (Steam Collection)](https://steamcommunity.com/sharedfiles/filedetails/?id=3854329679)
- Compatible with [Republic UI](https://steamcommunity.com/sharedfiles/filedetails/?id=3851990205) and the stock interface
- [Original mod by Fantic](https://steamcommunity.com/sharedfiles/filedetails/?id=3825558097)
- [Upstream source](https://github.com/pautov-ya/WRSR-EfficientLogistics)
- [TesmioLoader installation guide](https://steamcommunity.com/sharedfiles/filedetails/?id=3773169177)
- [Changelog](CHANGELOG.md)

## Install

Install TesmioLoader and start the game through TesmioLauncher with **efficientlogistics_tesmio** enabled. Disable or unsubscribe from the original Efficient Logistics when using this port. To install a GitHub build manually, copy the DLL and INI into `tesmioloader/plugins/`.

## Settings

Copy `efficientlogistics_tesmio.ini` to `tesmioloader/user_config/` so your changes survive Workshop updates. Restart the game after editing it.

| Key | Default | Behavior |
| --- | --- | --- |
| `enabled` | 1 | Enable the plugin |
| `max_extra_sites` | 3 | Maximum additional stops on one run. Zero disables dispatch changes |
| `max_distance_m` | 0 | Max distance from the original stop in meters. Zero permits any distance |
| `min_extra_t` | 0.1 | Minimum extra delivery in tonnes |
| `load_margin_t` | 0.2 | Construction load margin in tonnes |
| `clear_rest` | 1 | Discard leftover construction cargo after the last worksite |
| `logistics` | 1 | Include road distribution offices |
| `mixed_cargo` | 1 | Use spare space for compatible cargo at the same pickup on road distribution and construction trips. The extra stops setting also caps the number of additional resources |
| `log` | 0 | Write dispatch decisions to `tesmioloader.log` |

Single-resource trip shares live in memory. After loading a saved republic the game estimates cargo in transit from the truck's remaining stops, which can temporarily change dispatch decisions.

## Build

On Linux, install MinGW-w64 with its x86-64 C++ compiler and run `./build.sh`. Set `CXX` to select another compatible compiler. The build creates `build/efficientlogistics_tesmio.dll` and `build/efficientlogistics_tesmio.ini`.

The port retains the original GPL-3.0 license and uses the TesmioLoader API. The original game research remains under [docs](docs/). [1.2.0.9 port notes](docs/port-1.2.0.9.md), [License](LICENSE)
