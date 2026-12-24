# Trials Frontier – PortMaster port (aarch64)
![Trials Frontier on RG35XXH](screenshot/FrontierLogo.webp)

An unofficial port of Trials Frontier (RedLynx / Ubisoft) from Android to Linux handhelds. A small loader (`tfhost`) runs the game's native libraries on top of SDL2 and OpenGL ES 2.

This repo **does not contain game files**. You need your own APK (arm64) and OBB.
![Trials Frontier](screenshot/apkobb.png)

## Status

| Page | Description |
|---|---|
| Tested device | Anbernic RG35XXH, muOS |
| Gameplay, sound, performance | Runs well in early tests |
| Tested APK version | build 561 (`com.ubisoft.redlynx.trialsfrontier.ggp`) |
| Untested | Latest version of four-button on-screen mapping, long-term progress, save data |

The official servers have been shut down, so online features are not working. In-game purchases are disabled.

## Install

1. Copy `Trials Frontier.sh` to `ROMS/PORTS`, and the `trialsfrontier` folder to the `ports` folder.
2. Place the APK and `main.561.com.ubisoft.redlynx.trialsfrontier.ggp.obb` in `ports/trialsfrontier/gamedata/`.
3. Run. Extract the files first.

## Controls

| Buttons | Functions |
|---|---|
| R2 | Right arrow on screen |
| L2 | Left arrow on screen |
| Left analog / D-pad left-right / L1-R1 | Tilt bike |
| Right analog | Move cursor |
| R3, or A when cursor appears | Click |
| Start | Pause |
| Y | Back arrow (top right) |
| Select | Back |
| Select + Start | Exit |

## Build

```sh
sudo apt-get install libsdl2-dev libsdl2-mixer-dev
pip install ziglang
sh build.sh
```

Run on Linux aarch64. The output is in `out/`; copy `out/tfhost` and `out/lib/` to the ports folder. This script has not been tested on a clean runner.

## If you encounter problems

Include `ports/trialsfrontier/log.txt` and a screenshot.

## Credits

- `fakejni` from the portmaster-unity project (see `licenses/`)
- `stb_truetype` by Sean Barrett (public domain / MIT)

Trials Frontier is a trademark owned by its respective owners. This project is not affiliated with Ubisoft or RedLynx.

 
