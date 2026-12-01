# HOTD4 native Linux preview

This builder creates the Arcade executable locally from a supported extracted HOTD4 Rev A dump. It uses x86-64 Linux, SDL2, OpenGL and OpenAL. Install the build dependencies from your distribution. On Ubuntu and Debian:

```sh
sudo apt install build-essential cmake ninja-build python3 python3-pyelftools python3-capstone libgl-dev libsdl2-dev libopenal-dev zlib1g-dev
python3 tools/build_linux.py --dump "/path/to/disk0" --output "$HOME/Games/HOTD4"
```

Keep the output on a Linux filesystem if possible. The first build lifts the supported arcade executable and copies the assets to the installation. Later builds can reuse the generated code. Pass `--jobs 2` to limit compiler workers on a machine with limited RAM or `--validate-only` to check the dump before building.

Start `Play HOTD4` from the installation directory. You can add this file as a non-Steam game and use the Linux executable directly.

- Use **5** for a credit, **1** or **Enter** to start, left click to fire, right click to reload and **Space** for the grenade. **Esc** exits Arcade.
- The game reads graphics, sound and keyboard settings from `game/disk0/elf/lindbergh.ini` in the installation. It saves arcade data in `lindbergh_nvram.bin` at the installation root.
- Set `gamepad = 1` for SDL gamepad aiming. Either stick aims, **RT / A** fires, **X / LB** reloads, **LT / B** throws a grenade, **Y / RB** changes fire mode, **Menu / Start** joins and **L3** inserts a credit.

The preview supports Arcade. The Windows desktop launcher still provides Game Library, chapter practice, its pause settings and VR. Use a separate output directory for the Linux build.
