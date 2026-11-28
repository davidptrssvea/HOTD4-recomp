# HOTD4 v1.3.25 – Music playback and SDL startup fixes

- Fixed intermittent music skips when a streaming audio loop reaches its buffer boundary. The reporter completed a playthrough with the test build and confirmed that music, gunshots, and voices played correctly. [Issue #22](https://github.com/davidptrssvea/HOTD4-recomp/issues/22#issuecomment-7236779396)
- Fixed the Windows startup error **Failed loading SDL3 library** on installations built with SDL2's compatibility layer. Setup and the updater now place the matching SDL3 runtime beside the game when the toolchain uses that layer.

Update from **Updates > Download and install**. If the game fails to start, open the launcher to update, or extract the Local Builder ZIP to a separate folder and run `Setup.cmd`. Select your existing installation and the same arcade dump to retain your settings, saves, and trophies.
