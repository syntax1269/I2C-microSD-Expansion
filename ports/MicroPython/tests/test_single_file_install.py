"""Single-file install check for the MicroPython driver.

Runs without a board: copy only ``i2c_microsd.py`` into a clean temporary
directory, import it in a subprocess with a minimal ``machine`` stub and check
the version and public entry points. Run from ``ports/MicroPython``:

    PYTHONPATH=. python -m unittest tests/test_single_file_install.py -v
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest


class SingleFileInstall(unittest.TestCase):
    def test_only_i2c_microsd_py_is_needed(self):
        port_dir = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        source = os.path.join(port_dir, "i2c_microsd.py")
        with open(os.path.join(port_dir, "setup.py"), encoding="utf-8") as handle:
            setup_text = handle.read()
        match = re.search(r'^\s*version="([^"]+)",\s*$', setup_text, re.MULTILINE)
        self.assertIsNotNone(match, setup_text)
        expected_version = match.group(1)

        with tempfile.TemporaryDirectory() as install_dir:
            shutil.copy2(source, os.path.join(install_dir, "i2c_microsd.py"))
            self.assertEqual(
                sorted(os.listdir(install_dir)), ["i2c_microsd.py"]
            )
            script = (
                "import sys, types\n"
                "machine = types.ModuleType('machine')\n"
                "class I2C:\n"
                "    pass\n"
                "machine.I2C = I2C\n"
                "sys.modules['machine'] = machine\n"
                "import i2c_microsd\n"
                "assert i2c_microsd.__version__ == %r, i2c_microsd.__version__\n"
                "for name in ('I2CmicroSD', 'I2CmicroSDVfs', 'I2CSDBlockDev',\n"
                "             'Capabilities', 'AsyncOp', 'open_file'):\n"
                "    assert hasattr(i2c_microsd, name), name\n"
                "print('single-file-ok', i2c_microsd.__version__)\n"
            ) % expected_version
            env = dict(os.environ)
            env.pop("PYTHONPATH", None)
            result = subprocess.run(
                [sys.executable, "-c", script],
                cwd=install_dir,
                env=env,
                capture_output=True,
                text=True,
                timeout=60,
            )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("single-file-ok " + expected_version, result.stdout)


if __name__ == "__main__":
    unittest.main()
