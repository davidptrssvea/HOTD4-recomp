import contextlib
import importlib.util
import io
import json
import os
import shutil
from pathlib import Path
import subprocess
import sys
import unittest
from tempfile import TemporaryDirectory
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from build import runtime_dlls
from build_support import build_jobs, run


class LauncherRouteTests(unittest.TestCase):
    root = Path(__file__).resolve().parents[1]

    def test_profile_in_release(self):
        manifest = json.loads((self.root / 'package-manifest.json').read_bytes())
        paths = {f['path'] for f in manifest['files']}
        if (self.root / 'multiplayer/package_beta.py').is_file():
            # The online preview runs its own local Setup, outside RecompLauncher.
            self.assertTrue({'Setup.cmd', 'setup.ps1', 'tools/build.py'} <= paths)
            self.assertTrue({'recomplauncher.json', 'Play HOTD4.cmd'}.isdisjoint(paths))
            setup = (self.root / 'Setup.cmd').read_text()
            self.assertIn('start "" "%~dp0HOTD4 Online.exe"', setup)
            self.assertNotIn('Play HOTD4', setup)
            return
        self.assertIn('recomplauncher.json', paths)
        profile = json.loads((self.root / 'recomplauncher.json').read_bytes())
        self.assertEqual(profile['prepare']['program'], ['Setup.cmd'])
        self.assertEqual(profile['prepare']['args'], ['-RecompPrepare'])
        self.assertEqual(profile['start']['program'], ['Play HOTD4.cmd'])
        self.assertTrue({'Setup.cmd', 'Play HOTD4.cmd'} <= paths)

    @unittest.skipUnless(os.name == 'nt', 'Windows batch routing')
    def test_pinned_setup(self):
        with TemporaryDirectory(prefix='HOTD 4 ') as tmp:
            root = Path(tmp)
            for name in ('Setup.cmd', 'Play HOTD4.cmd'):
                shutil.copyfile(self.root / name, root / name)
            (root / 'setup.ps1').write_text('exit 42')
            def launch(*args, managed=True):
                env = dict(os.environ, RECOMPLAUNCHER='1' if managed else '')
                return subprocess.run([os.environ['COMSPEC'], '/d', '/c', 'Setup.cmd', *args],
                                      cwd=root, env=env, input=b'x', capture_output=True, timeout=15)
            if (self.root / 'multiplayer/package_beta.py').is_file():
                # Even with a managed environment, the MP installer
                # must forward validation to its own sibling setup.ps1.
                (root / 'setup.ps1').write_text("param([switch]$ValidateOnly)\n"
                                                 "if ($ValidateOnly) { exit 0 }\nexit 2")
                for managed in (True, False):
                    self.assertEqual(launch('-ValidateOnly', managed=managed).returncode, 0)
                    self.assertEqual(launch(managed=managed).returncode, 2)
                return
            self.assertIn(b'missing or incomplete', launch().stderr)
            for base in (root, root / 'recompdata'):
                install = base / 'HOTD4-PC'
                app = install / 'HOTD4_Recomp'
                app.mkdir(parents=True)
                (install / 'local-build.json').touch()
                (install / 'Play HOTD4.cmd').touch()
                (app / 'hotd4-desktop.exe').touch()
                shutil.copyfile(Path(os.environ['SystemRoot']) / 'System32/whoami.exe',
                                install / 'Play HOTD4.exe')
                for _ in range(2):
                    self.assertEqual(launch().returncode, 0)
                self.assertEqual(launch('-RecompPrepare').returncode, 42)
                self.assertEqual(launch(managed=False).returncode, 42)


class BuildSupportTests(unittest.TestCase):
    def test_memory_budget(self):
        gib = 1024**3
        self.assertEqual(build_jobs(memory=gib, cpus=32), 1)
        self.assertEqual(build_jobs(memory=5*gib, cpus=32), 2)
        self.assertEqual(build_jobs(memory=64*gib, cpus=32), 8)
        self.assertEqual(build_jobs(memory=64*gib, cpus=2), 2)
        self.assertEqual(build_jobs(3, memory=gib, cpus=32), 3)
        with self.assertRaises(ValueError):
            build_jobs(-1)

    def test_command_exit_and_redirect(self):
        import tempfile
        with tempfile.TemporaryFile() as output:
            run([sys.executable, '-c', "print('generated source')"], stdout=output)
            output.seek(0)
            self.assertEqual(output.read().strip(), b'generated source')
        with self.assertRaises(subprocess.CalledProcessError) as failure:
            run([sys.executable, '-c', 'raise SystemExit(7)'])
        self.assertEqual(failure.exception.returncode, 7)


class RuntimeDllTests(unittest.TestCase):
    def test_sdl_runtime_packaging(self):
        imports = {
            'hotd4.exe': 'DLL Name: SDL2.dll',
            'SDL2.dll': '',
            'SDL3.dll': 'DLL Name: runtime-helper.dll',
            'runtime-helper.dll': '',
        }
        for label, sdl2, has_sdl3, expected in (
            ('native SDL2', b'SDL2', False, {'SDL2.dll'}),
            ('compat with SDL3', b'SDL3.dll', True, {'SDL2.dll', 'SDL3.dll', 'runtime-helper.dll'}),
            ('wide uppercase', 'SDL3.DLL'.encode('utf-16le'), True, {'SDL2.dll', 'SDL3.dll', 'runtime-helper.dll'}),
            ('lowercase missing', b'sdl3.dll', False, None),
            ('compat without SDL3', b'SDL3.dll', False, None),
        ):
            with self.subTest(label=label), TemporaryDirectory() as directory:
                bin_dir = Path(directory)
                (bin_dir / 'SDL2.dll').write_bytes(sdl2)
                (bin_dir / 'runtime-helper.dll').touch()
                if has_sdl3:
                    (bin_dir / 'SDL3.dll').touch()
                with patch('build.subprocess.check_output', side_effect=lambda args, **kwargs: imports[Path(args[-1]).name]):
                    if expected is None:
                        with self.assertRaisesRegex(ValueError, 'needs SDL3.dll'):
                            runtime_dlls([bin_dir / 'hotd4.exe'], bin_dir)
                    else:
                        dlls = runtime_dlls([bin_dir / 'hotd4.exe'], bin_dir)
                        self.assertEqual(set(dlls), expected)
                        self.assertTrue(all(file.parent == bin_dir for file in dlls.values()))


if __name__ == '__main__':
    unittest.main()
