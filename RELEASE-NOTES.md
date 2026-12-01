# HOTD4 native Linux preview 1

Build HOTD4 Arcade directly on x86-64 Linux using an extracted, supported Rev A arcade dump. The builder checks the dump, compiles locally and installs a direct **Play HOTD4** shortcut. The game uses SDL2, OpenGL and OpenAL.

- Use the mouse and keyboard or enable SDL gamepad aiming in the installed `lindbergh.ini`.
- The installation keeps its settings and cabinet save on subsequent builds.
- This preview fixes a shader linking failure observed with Mesa during gameplay.

The preview was tested on Ubuntu 24.04 under WSL2, including Chapter 1 graphics, credits and cabinet input. The SDL gamepad test used a virtual controller. Steam Deck and physical lightgun coverage are pending.

See [Linux setup](https://github.com/davidptrssvea/HOTD4-recomp/blob/v1.3.26-linux.1/LINUX.md) for dependencies, installation, settings and controls.
