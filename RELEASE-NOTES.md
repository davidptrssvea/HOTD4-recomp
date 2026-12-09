# HOTD4 v1.3.27

This Windows desktop update fixes the HUD and ranking screens in The House of the Dead 4 Rev. A. These fixes address [issue #32](https://github.com/davidptrssvea/HOTD4-recomp/issues/32).

- The in-game score display draws its text at the output size. Repeated digits have consistent weight at 540p.
- The arcade rankings keep initials, scores, and rank labels aligned on each row.
- The name-entry grid has even spacing, initials line up with their slots, and the original reticle and hit detection use the same coordinates.

In-game verification covered 960 × 540 and 720 × 540. Automated mouse shots selected A, B, C, and END and reached the arcade rankings in both modes.

Update from **Updates > Download and install**. For a manual update, extract the Local Builder ZIP, run `Setup.cmd`, and select your existing installation and the same arcade dump to retain settings, saves, and trophies.
