import contextlib
import importlib.util
import io
from pathlib import Path
import subprocess
import sys
import unittest
from tempfile import TemporaryDirectory
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from build import runtime_dlls
from build_support import build_jobs, run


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
