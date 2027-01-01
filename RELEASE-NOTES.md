# HOTD4 v1.3.51 for Windows

## Fix for Portable setup and Sveakungen Arcade (issue #67)

- Setup now handles square brackets in the Local Builder and compiler paths during step 5 of 6. This fixes the reported `ninja: error: unknown target 'hotd4'` failure and the related compiler detection error.
- Setup gives CMake temporary paths and keeps your chosen installation and tool-cache folders in place. Normal paths keep using the existing build cache.

## How to retry

If setup failed on v1.3.50, select **Download & run setup** again in Sveakungen Arcade or extract the new Local Builder into a fresh folder and run **Setup.cmd**. Select your original supported Rev. A dump, the same destination and the same tool storage option. You can keep the brackets and reuse your downloaded tools.

Working installations do not need to be rebuilt for this installer fix. Both Standard and No-Artwork builders require your own game files.
