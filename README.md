# VRoid Avatar for NieR:Automata

Play the Steam version of NieR:Automata as your own VRoid avatar instead of 2B. The avatar uses 2B's animations, keeps its own proportions, and is scaled to 2B's height.

> **Status:** tested with generated stand-in game files and avatars, not yet with the real game. See [Testing](#testing).

## Install

1. Download [`release/VRoidNierAutomata.zip`](release/VRoidNierAutomata.zip).
2. In Steam, right-click NieR:Automata > Manage > Browse local files. Extract the zip there, so `dinput8.dll` sits next to `NieRAutomata.exe`.
3. Put your avatar's `.vrm` in the new `VRoid` folder (VRoid Studio: Export > Export as VRM).
4. Start the game from Steam.

The first start with a new avatar shows a short "Preparing" window.

- **Switch avatar:** replace the `.vrm`. With several in the folder, you choose at each start.
- **Back to 2B:** take every `.vrm` out of `VRoid` and start the game once.
- **Uninstall:** go back to 2B first, then delete `dinput8.dll` and the `VRoid` folder.
- **Steam Deck / Linux:** set the launch option `WINEDLLOVERRIDES="dinput8=n,b" %command%`.
- **Another mod already uses `dinput8.dll`:** rename that one to `dinput8_chain.dll`; both will load.

Height, texture size and physics can be changed in `VRoid/settings.ini`.

## Limits

- The face keeps its neutral expression: VRoid and 2B animate faces in incompatible ways.
- Hair and skirts use 2B's own physics, so they share her number of moving strands and panels and her stiffness. Very long hair or skirts may pass through the body. Other loose parts (ears, sleeves, ribbons on the body) do not swing.
- Pre-rendered videos still show 2B. 9S and A2 are not changed.
- Avatars use the game's own lighting, not VRoid's toon shading.
- Semi-transparent parts become either solid or cut out.

## How it works

`dinput8.dll` runs before the game's own code. It reads 2B's model (`pl0000`, and `pl000d` with the DLC) from your own game archives, fits the avatar to her skeleton, and writes the result to `data/pl`, where the game looks for loose files first. Original archives are never changed, and files from other mods are set aside and put back. No game assets are included here.

2B's bone rotations and hierarchy stay the same and only joint positions move, which is how the avatar keeps its own limb lengths. The bone that carries body height stays where it was, so the feet stay on the ground.

**Physics:** the game already simulates 2B's hair and skirt bones. The mod reads her cloth files (`.clp`) to find those bone chains, lays them along the avatar's hair strands and skirt, and attaches the avatar to them. The cloth files themselves are not changed. If they cannot be understood, hair and skirt follow the body instead.

If the game files do not look as expected, the mod stops, says so, and the normal 2B is used.

## Testing

`make` (needs `g++` and `g++-mingw-w64-x86-64-posix`), then `tests/run.sh WORKDIR`. The tests generate a stand-in game folder and avatars, parse the converted model with a separate reader, and check height, proportions, poses, that hair and skirt hang on simulated bones, and that damaged files are refused. `tests/wine_run.sh` runs the real DLL under Wine.
