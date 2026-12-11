<div align="center">
  <img src="./Assets/logo.webp" alt="GardenGate" style="width: 10rem;">
  <h1 style="font-size: 2.5rem; margin-top: 0.5rem;">GardenGate</h1>
</div>

<p align="center">
Private servers for Plants vs. Zombies Garden Warfare 1, 2 & Battle for Neighborville
</p>

<p align="center">
  <a href="https://discord.gg/sEs9NcUrF9">
    <img src="https://img.shields.io/discord/1425183662080659570?label=Discord&logo=discord">
  </a>
  <a href="https://fluxer.gg/iOJwMvUg">
    <img src="https://img.shields.io/badge/Fluxer-Join-7C5CFC?logo=fluxer&logoColor=white">
  </a>
</p>

## Roadmap
### What's done:
* Offsets
* Joining
* Hosting servers (through client)
* Dedicated server support
* Playlists
* Unlockers that unlock every item

### What's not done (TODO):
* Same issues as [this](https://github.com/BreakfastBrainz2/PvZCypress/issues/1) when hosted as dedicated server
* Add support for Epic Games Launcher (Launcher/protonfix) (Testers needed)
* Ability to change Loadscreen_GamemodeName / Loadscreen_LevelName / Loadscreen_LevelDescription / Loadscreen_UIAssetPath
* Fix enchanted gardens/graveyards to be planted (these spawn entirely randomly) (e.g. boney island)
* [Closing a client](./Assets/client.webp) through the console instead of the game tricks the server into believing you are still connected, so attempting to load into another level causes the entire server to softlock.
* Fix Zombopolis last, several doorways in the center area are blocked for clients. Host and bots can pass through, but clients and their objects (e.g. bean bombs) cannot.
* Fix Zomburbia Zombot fuses on last point unable to be broken.

## Directory structure
| Directory | Description                 |
|-----------|-----------------------------|
| `Assets` | Related assets               |
| `Container` | Container files           |
| `DLL` | DLL injected to the game client |
| `Docs` | Documentation                  |
| `Launcher` | Launcher application       |
| `Mods` | QoL mods                       |

## Credits
- sonicrat
- nocss
- twig
- objectiveswift
- blueballoon
- eshaydev
- megadwarf47
- thetortoiseman
- hdified
- puro420

### Mods
- hdified (Level Control Menu)
- thetortoiseman (Return to backyard fix)

### Third-Party
Following open-source projects were used:
- [MinHook](https://github.com/TsudaKageyu/minhook)
- [Kyber](https://github.com/ArmchairDevelopers/Kyber)
- [Maxima](https://github.com/ArmchairDevelopers/Maxima)
- [PRoCon](https://github.com/AdKats/Procon-1)
- [Spdlog](https://github.com/gabime/spdlog)
- [ImGui](https://github.com/ocornut/imgui)
- [XDelta](https://en.wikipedia.org/wiki/Xdelta)
- [Json](https://www.json.org/json-en.html)
- [LLVM](https://github.com/llvm/llvm-project)
- [Msvc-wine](https://github.com/mstorsjo/msvc-wine)
