# HOTD4 v1.3.44 • Online Co-op Beta 04

Experimental two-player co-op for Windows x64. Both players run a local copy of HOTD4 Rev. A. Players exchange inputs and synchronization checks. No screen streaming or game download from another player.

## Install alongside HOTD4

1. Download HOTD4-Online-v1.3.44-beta.4.zip from the prerelease assets. Extract the entire folder to a short writable path outside your existing game, for example D:\Games\HOTD4-Online. Keep several GB free for a second copy, compiler and temporary build files.
2. Run Setup.cmd. Choose your existing HOTD4-PC folder, its game\disk0 subfolder or your own supported Rev. A (DVP-0003A) dump. Both players must do this locally. The first build downloads build tools and can take several minutes. No separate Python installation is needed.
3. Setup opens HOTD4 Online.exe. Use that file for future sessions. Keep using the normal Play HOTD4.exe for single-player.

Setup copies game data locally into Beta and builds a separate desktop executable. The beta stores preferences in Beta\local-settings.json and uses fresh session-specific NVRAM under Beta\runs. It does not import normal settings, scores or saves. The normal launcher and its updater stay separate. Close the game and remove the extracted beta folder to uninstall. Never redistribute a folder after setup.

### If CMake keeps restarting

Beta 04 ships with fixed archive dates. Before building, Setup corrects future modification times on verified source files in this beta folder. The selected game files and Windows clock are left alone. If Setup cannot update a date, check the Windows clock and time zone, then extract the entire ZIP into a new writable folder. Please include the Setup log if the problem persists. Both players need the same beta version.

## Play online

- Choose input, display and crosshair before connecting. For guns use one active device per PC.
- Player 1 selects **Host Online**, then **Copy Invite**. Send it privately to a trusted friend.
- Player 2 copies just the invitation and selects **Paste & Join**. Alternatively paste into the box first. Both players must use the same beta. The game starts automatically.
- The room waits for ten minutes. Stop ends the session. Create a fresh invitation to play again. Your clipboard can retain an invite. Treat it as a password.
- Internet mode uses Iroh 2.0.0, public n0 relays and encrypted connections. Direct connections may reveal your IP to the other player. No manual port forwarding is required. Network restrictions and relay availability can affect connectivity. Local network mode uses a separate unencrypted protocol for trusted LANs only.
- Left click fires, right reloads, G throws a grenade, S simulates shaking, C inserts a credit and Enter starts. Network play uses a separate launcher and disables the normal pause menu. This test targets desktop mouse and light gun play.

## Feedback

Please report both Windows versions, controllers, Direct or Relay, ping, chapter, what each player saw and whether it repeats. Include both game.log files from Beta\runs\<session>\P1 and P2 on the respective PCs after reviewing them for private information. For setup failures check Beta\HOTD4-Builder\Logs. Never post invitations, dumps, generated code or game binaries.

Thanks to Kharvox for the original HOTD4 lockstep work. This experimental build uses the v1.3.44 desktop runtime with a separate co-op launcher. No arcade files, generated game code or prebuilt game executable are included.
