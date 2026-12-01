# HOTD4 native Linux preview

Download and extract [HOTD4-Local-Builder-v1.3.26-linux.1.zip](https://github.com/davidptrssvea/HOTD4-recomp/releases/tag/v1.3.26-linux.1). Run the builder from the extracted ZIP folder.

## Required arcade dump

Use the extracted **HOTD4 Rev A (DVP-0003A)** arcade dump. Point `--dump` at the folder that contains the executable and data folders. A typical `disk0` layout looks like this.

```text
disk0/
├── elf/
│   └── hod4M.elf
├── fs/
└── drv/
```

The builder also recognizes this layout under the selected dump folder.

```text
dump/
├── hod4prog/
│   └── hod4M.elf
├── hod4data/
└── hod4drv/
```

Keep the complete data and driver folders for your layout. The builder can prepare the HD-compatible executable locally from stock Rev A. It also recognizes a verified `hod4Ms_HD.elf` alongside `hod4M.elf`. [Supported HOTD4 layouts and SHA-256 checksums](https://github.com/davidptrssvea/HOTD4-recomp/blob/v1.3.26-linux.1/tools/elf-variants.json)

## Build on Linux

This builder creates the Arcade executable locally from a supported extracted HOTD4 Rev A dump. It uses x86-64 Linux, SDL2, OpenGL and OpenAL. Install the build dependencies from your distribution. The commands below show the setup on Ubuntu or Debian.

```sh
sudo apt install build-essential cmake ninja-build python3 python3-pyelftools python3-capstone libgl-dev libsdl2-dev libopenal-dev zlib1g-dev
python3 tools/build_linux.py --dump "/path/to/disk0" --output "$HOME/Games/HOTD4"
```

Keep the output on a Linux filesystem if possible. The first build lifts the supported arcade executable and copies the assets to the installation. Later builds can reuse the generated code. Pass `--jobs 2` to limit compiler workers on a machine with limited RAM or `--validate-only` to check the dump before building.

## Find the Linux launcher

After a successful build, `tools/build_linux.py` creates the executable script `Play HOTD4` at the top level of the directory you passed to `--output`. The final `Build complete. Start:` line gives the full path. The `.cmd` files in the extracted ZIP are Windows launchers.

With the example output directory above, run this command to start Arcade.

```sh
"$HOME/Games/HOTD4/Play HOTD4"
```

If the `Play` file is missing, check the `--output` path and look for the build completion message. `--validate-only` checks the dump. Run the full build to create the launcher.

## Add the game to Steam

1. In the Steam desktop client on Linux, open **Games → Add a Non-Steam Game to My Library → Browse**.
2. Select `Play HOTD4` inside your `--output` folder. The script has no filename extension. If the file picker filters it out, enter the full path to the script.
3. Click **Add Selected Programs**. Leave **Force the use of a specific Steam Play compatibility tool** unchecked in the shortcut’s **Properties → Compatibility**. Steam launches the script as a native Linux program.

[Steam's guide to adding non-Steam games](https://help.steampowered.com/en/faqs/view/4B8B-9697-2338-40EC)

## Controls and settings

- Use **5** for a credit, **1** or **Enter** to start, left click to fire, right click to reload and **Space** for the grenade. **Esc** exits Arcade.
- The game reads graphics, sound and keyboard settings from `game/disk0/elf/lindbergh.ini` in the installation. It saves arcade data in `lindbergh_nvram.bin` at the installation root.
- Set `gamepad = 1` for SDL gamepad aiming. Either stick aims, **RT / A** fires, **X / LB** reloads, **LT / B** throws a grenade, **Y / RB** changes fire mode, **Menu / Start** joins and **L3** inserts a credit.

The preview supports Arcade. The Windows desktop launcher still provides Game Library, chapter practice, its pause settings and VR. Use a separate output directory for the Linux build.
