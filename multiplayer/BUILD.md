# Online launcher build

The release ZIP adds a frozen launcher to the verified local builder. GitHub source archives do not include the frozen launcher. Use the prerelease asset to play.

For maintainers, use Windows x64, CPython 3.14 and an isolated virtual environment. From the repository root run

```
python -m pip install iroh==2.0.0 pyinstaller==6.22.3
python -m PyInstaller --clean --windowed --onedir --name "HOTD4 Online" --workpath freeze --collect-binaries iroh multiplayer/launcher.py
python multiplayer/package_beta.py
```

The packaging script reads only the manifest, multiplayer sources, documentation, notices and frozen launcher output. Keep the line endings of the manifest and its inputs unchanged. After source edits refresh the SHA-256 values in package-manifest.json. Never include a generated game executable or local build folders in a release.

After Setup, the frozen launcher accepts --self-test to check the local build and --sync-test to start two hidden local game processes using Iroh with synthetic inputs. The latter requires Internet access. The comparison report goes into Beta/runs under the session number. Run multiplayer/test_ui.py with Python and Iroh to exercise separate launchers. These checks do not substitute for two remote players.
