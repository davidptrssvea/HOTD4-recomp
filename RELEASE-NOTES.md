# HOTD4 v1.3.49-preview.1 for Windows

## Justice ramp effect at high resolutions (#57)

The game can request a 3840 × 2160 screen copy even when the drawable area is only 1920 × 1080. This can leave most of the wave effect black. The Windows desktop renderer now resolves the visible viewport and scales it into the full distortion texture when the two sizes differ. Matching sizes keep the original copy path.

**Testing:** I reproduced the partial black screen in the Chapter 1 Justice sequence using a hidden test build that jumps to the encounter. I verified the correction with a 4K game setting on a 1080p surface with 4× MSAA and on a 1440p surface with MSAA off. A native 4K run with 4× MSAA retained the original path. The reporter's exact fullscreen configuration still needs confirmation.

## How to try it

1. Download the Local Builder ZIP and run Setup into a separate folder using your own supported arcade data. Keep your stable install. The stable updater does not install previews.
2. Run **Play HOTD4 (Performance Log).cmd** at your usual resolution. Check the slide and splash during the Justice fight and exit normally.
3. Please report your desktop and game resolutions in [#57](https://github.com/davidptrssvea/HOTD4-recomp/issues/57). If the effect is still incomplete, attach the .graphics.txt file from Performance Logs. Both console and GUI performance launches now capture the graphics diagnostics.

Includes the v1.3.48 in-memory Chapter 2 correction, installer retry changes and earlier preview options for cutscene edges and vertical lightgun shake. The shake option remains off by default. No separate movie patch is required.
