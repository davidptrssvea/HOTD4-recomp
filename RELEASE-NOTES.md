## HOTD4 Online Co-op Beta 04 • Windows x64

This prerelease adds two-player Internet co-op to the v1.3.44 desktop runtime. Thanks to Kharvox for the original lockstep work.

### Setup fix

Thanks to Skohix for reporting the CMake regeneration loop. Beta 04 uses fixed ZIP dates and automatically corrects future timestamps on verified beta source files before building. No manual PowerShell commands or clock changes are needed.

Both players should use Beta 04. Extract into a fresh folder alongside your existing installation, including if you tested Beta 03.

**Get the HOTD4-Online-v1.3.44-beta.4.zip asset.** The automatic source archives lack the packaged launcher.

1. Both players extract the complete ZIP into a new writable folder outside the normal game installation.
2. Run **Setup.cmd** and select your existing **HOTD4-PC** folder or your own supported Rev. A disk0. Allow several GB for a separate local copy, compiler and build files. The first build takes several minutes. No manual Python installation is required.
3. Open **HOTD4 Online.exe**. Pick your controls before connecting. P1 selects **Host Online → Copy Invite** and sends the invitation privately. P2 copies the invitation and selects **Paste & Join**.

The normal launcher, updater, settings and saves stay separate. Each session has fresh NVRAM. Close the game and remove the extracted beta folder to uninstall. No game data or prebuilt game executable is included. Please share the release link only.

### What to expect

- Intended for a mouse or one light gun per PC. The regular pause menu is disabled. Local network mode is still available for trusted LANs.
- Internet mode uses encrypted Iroh connections and public n0 relays. No manual port forwarding is required. Direct connections may reveal your IP to your friend. Keep invitations private. Rooms wait for up to ten minutes.
- Tested with two local game processes, two launchers, automated inputs, disconnects and version mismatches. All 21 checkpoints in the 1,200-step packaged test and all 11 in the 600-step UI test matched. Actual gameplay between separate households, physical light guns and a full campaign still need community testing.

[Setup and controls](https://github.com/davidptrssvea/HOTD4-recomp/blob/mp-v1.3.44-beta.4/ONLINE.md) · [Report a problem](https://github.com/davidptrssvea/HOTD4-recomp/issues/new)

Please include both players' inputs, Direct/Relay, ping, chapter and what happened. Review both players' Beta/runs session logs for private details before sharing. Never post an invite or game files.
