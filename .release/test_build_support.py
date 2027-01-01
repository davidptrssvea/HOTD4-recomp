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
from build import runtime_dlls, copy_dump_file
from build_support import build_jobs, cmake_paths, run


class CMakePathTests(unittest.TestCase):
    def test_existing_cache_for_plain_paths(self):
        root, prefix = Path("builder"), Path("tools/mingw64")
        with cmake_paths(root, prefix) as paths:
            self.assertEqual(paths, (root / "source", root, prefix))

    def test_arcade_and_portable_paths(self):
        with TemporaryDirectory() as folder:
            base = Path(folder)
            for builder, toolchain in [
                ('Arcade [user]', 'tools'),
                ('builder', 'HOTD 4 [2005] [Sega]'),
                ('Arcade [user]', 'HOTD 4 [2005] [Sega]'),
            ]:
                root, prefix = base / builder, base / toolchain / 'mingw64'
                for d in (root / 'source', prefix):
                    d.mkdir(parents=True, exist_ok=True)
                    (d / 'original').write_text('kept')
                with self.subTest(builder=builder, toolchain=toolchain):
                    with self.assertRaisesRegex(RuntimeError, 'cancelled'):
                        with cmake_paths(root, prefix) as (src, work, tools):
                            for path in (src, work, tools):
                                self.assertNotRegex(str(path), r'[\[\]]')
                            for d in (src, tools):
                                self.assertEqual((d / 'original').read_text(), 'kept')
                            (work / 'CMakeCache.txt').write_text('temporary')
                            raise RuntimeError('cancelled')
                    self.assertFalse(work.exists())
                    for d in (root / 'source', prefix):
                        self.assertEqual((d / 'original').read_text(), 'kept')

    def test_copy_if_junctions_unavailable(self):
        with TemporaryDirectory() as folder:
            root = Path(folder) / '[builder]'
            src = root / 'source'
            src.mkdir(parents=True)
            (src / 'input.c').write_text('original')
            with patch.dict(sys.modules, {'_winapi': None}):
                with cmake_paths(root, Path(folder)) as (copy, work, tools):
                    self.assertEqual((copy / 'input.c').read_text(), 'original')
                    (copy / 'input.c').write_text('changed')
            self.assertFalse(work.exists())
            self.assertEqual((src / 'input.c').read_text(), 'original')


class DumpRetryTests(unittest.TestCase):
    def setUp(self):
        import stat
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.src = self.root / "source" / "afs" / "bank2als.pl"
        self.src.parent.mkdir(parents=True)
        self.src.write_bytes(b"old")
        self.src.chmod(stat.S_IREAD)
        self.dst = self.root / "installed" / "afs" / self.src.name
        self.retry()

    def retry(self):
        shutil.copytree(self.root / "source", self.root / "installed",
                        dirs_exist_ok=True, copy_function=copy_dump_file)

    def test_identical_readonly_retry(self):
        with patch("build.shutil.copy2", side_effect=AssertionError):
            self.retry()
        self.assertEqual(self.dst.read_bytes(), b"old")
        self.assertFalse(self.src.stat().st_mode & 0o200)

    def test_changed_same_size(self):
        other = self.root / "new"
        other.write_bytes(b"new")
        copy_dump_file(other, self.dst)
        self.assertEqual(self.dst.read_bytes(), b"new")
        self.assertEqual(self.src.read_bytes(), b"old")

    def test_replace_failure(self):
        other = self.root / "new"
        other.write_bytes(b"new")
        other.chmod(0o400)
        with patch.object(Path, "replace", side_effect=PermissionError), self.assertRaises(PermissionError):
            copy_dump_file(other, self.dst)
        self.assertEqual(self.dst.read_bytes(), b"old")
        self.assertFalse(self.dst.stat().st_mode & 0o200)
        self.assertEqual(list(self.dst.parent.iterdir()), [self.dst])

    def test_same_file(self):
        with self.assertRaises(OSError):
            copy_dump_file(self.src, self.src)
        self.assertEqual(self.src.read_bytes(), b"old")


class LauncherRouteTests(unittest.TestCase):
    root = Path(__file__).resolve().parents[1]

    def test_profile_in_release(self):
        manifest = json.loads((self.root / 'package-manifest.json').read_bytes())
        paths = {f['path'] for f in manifest['files']}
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
