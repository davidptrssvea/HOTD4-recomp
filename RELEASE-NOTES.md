# HOTD4 v1.3.47-preview.1

Windows desktop preview. Extract the Local Builder ZIP and run **Setup.cmd** with your own Rev. A files in a separate installation. The stable updater does not recognize preview version labels.

- **Cutscene edges (#56)**. Full-width widescreen movies extend two pixels past each side at 1080p and four at 4K. Please check the opening movie for remaining green lines. Inset movies and 4:3 layouts keep their original framing.
- **Lightgun shake (#28)**. In Graphics and input, select Lightgun (Raw Input), enable **Vertical shake to reload / escape grabs (preview)** and save. With the pointer on screen, move up, down and up quickly, covering at least 8% of screen height each time. This uses absolute aim tracking and defaults to off.
- **Justice wave (#57)**. Added limited [wave] logging to identify which copy sizes the game uses above 1080p. The 4K black area remains under investigation. From the installation folder in PowerShell, run `$env:HOTD4_PERFORMANCE_LOG='1'` followed by `& '.\Play HOTD4.exe'` and exit the game normally. The Performance Logs folder will contain a .graphics.txt file with wave and movie layout details.

Synthetic C tests cover the movie geometry, gesture and reload signals, and existing wave workaround. In-game rendering and physical Sinden behavior still need confirmation.
