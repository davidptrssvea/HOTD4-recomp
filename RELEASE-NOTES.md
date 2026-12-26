# HOTD4 v1.3.48

## Chapter 2 cutscene fix for Windows (#55)

- Fixes a brief red flash around 13.5 seconds into the affected cutscene. The player reconstructs a small damaged region during playback using a correction derived from nearby frames.
- The correction runs in memory only for the known damaged SHA-256 of `stage2_s03_c01.sfd`. Other copies pass through unchanged. No movie files are included or rewritten. Audio and timing are preserved.

Use the regular in-game updater or run Setup from the Local Builder ZIP. No separate preview launcher or manual movie replacement is needed.
