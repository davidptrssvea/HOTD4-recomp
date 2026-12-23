# HOTD4 v1.3.46

## Invisible enemies and missing models

This stable release includes the shader fixes from AMD Preview 1 for #54 and #62, along with the widescreen HUD and Justice water fixes from v1.3.45.

- Fixed a shader compilation failure that could make enemies invisible while they could still hit you. The game now copies texture coordinates before modifying them and corrects bone indices, color inputs and depth sampling.
- Isolated earlier OpenGL errors from movie shader linking. This addresses one possible cause of white cutscenes.

Update from the stable launcher or extract the Local Builder ZIP and run **Setup.cmd** with your own HOTD4 Rev. A files. The online co-op beta remains separate.

**AMD feedback welcome.** Please test the Chapter 1 intro and the first enemies at the doors. If anything is missing, include your GPU, driver version, resolution and any shader errors in #62. Remove personal paths before posting logs.
