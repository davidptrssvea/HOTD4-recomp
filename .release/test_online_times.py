"""Regression test for the Windows Online Beta builder. Run on Windows with Ninja and CMake."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / 'Beta/HOTD4-Builder/msys64/mingw64/bin'


def tool(name):
    cached = TOOLS / (name + '.exe')
    return str(cached) if cached.exists() else shutil.which(name)


class OnlineTimestamps(unittest.TestCase):
    def test_future_sources(self):
        with tempfile.TemporaryDirectory(prefix='Online beta dates ') as folder:
            root = Path(folder)
            src, build = root / 'source', root / 'build'
            (src / 'nested').mkdir(parents=True)
            main, nested = src / 'CMakeLists.txt', src / 'nested/CMakeLists.txt'
            main.write_text('cmake_minimum_required(VERSION 3.20)\nproject(probe NONE)\nadd_subdirectory(nested)\n')
            nested.write_text('# verified subdirectory\n')
            old, extra, dump = src / 'old.c', src / 'unlisted.c', root / 'game.dat'
            for item in (old, extra, dump):
                item.write_text('leave me alone\n')
            now = int(time.time())
            for path in (main, nested, extra, dump):
                os.utime(path, (now, now + 18 * 3600))
            os.utime(old, (now, now - 86400))
            files = [main, nested, old, extra, dump]
            before = {p: p.read_bytes() for p in files}
            times = {p: p.stat().st_mtime_ns for p in files}
            env = dict(os.environ, HOTD_TEST_ROOT=str(ROOT))
            script = """
                $ErrorActionPreference='Stop'
                . (Join-Path $env:HOTD_TEST_ROOT 'tools/setup_support.ps1')
                $files=@('source/CMakeLists.txt','source/nested/CMakeLists.txt','source/old.c','game.dat') |
                    ForEach-Object { [pscustomobject]@{path=$_} }
                Repair-OnlineSourceTimes -Root $PWD.Path -Files $files
            """
            def check(*args):
                return subprocess.check_output(args, cwd=root, env=env, stderr=subprocess.STDOUT,
                                               timeout=30, text=True, errors='replace')

            def repair():
                return check('powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command', script)

            ninja = tool('ninja')
            configure = [tool('cmake'), '-G', 'Ninja', '-S', str(src), '-B', str(build),
                         '-DCMAKE_MAKE_PROGRAM=' + ninja]
            probe = [ninja, '-C', str(build), '-n', '-d', 'explain', 'build.ninja']
            check(*configure)
            self.assertIn('older than most recent input', check(*probe))
            self.assertIn('Corrected future timestamps on 2 ', repair())
            for p in [main, nested]:
                self.assertLessEqual(p.stat().st_mtime_ns, time.time_ns())
            for p in [old, extra, dump]:
                self.assertEqual(p.stat().st_mtime_ns, times[p])
            self.assertEqual(before, {p: p.read_bytes() for p in files})
            fixed = [p.stat().st_mtime_ns for p in files]
            self.assertNotIn('Corrected', repair())
            self.assertEqual(fixed, [p.stat().st_mtime_ns for p in files])
            check(*configure)
            self.assertIn('no work to do', check(*probe))
            shutil.rmtree(build)
            check(*configure)
            self.assertIn('no work to do', check(*probe))


if __name__ == '__main__':
    unittest.main()
