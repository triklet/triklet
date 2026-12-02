"""check_format's suite: python -m unittest discover -s scripts -p "test_*.py"."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_format import checked  # noqa: E402


class CheckFormat(unittest.TestCase):
    def test_first_party_sources_are_checked(self):
        for path in ('lib/Config/ControlSet.cpp', 'platform/Ble/BleCentral.h', 'src/main.cpp',
                     'test/test_setup/test_setup.cpp', 'host/host_fclink.cpp'):
            self.assertTrue(checked(path), path)

    def test_generated_and_imported_files_are_not(self):
        for path in ('include/generated/target.h', 'platform/SerialRestore/slip.cpp',
                     'platform/SerialRestore/elrsSlave.cpp'):
            self.assertFalse(checked(path), path)

    def test_only_c_and_cpp_are_checked(self):
        for path in ('scripts/gen_web.py', 'web/index.html', 'platformio.ini'):
            self.assertFalse(checked(path), path)


if __name__ == '__main__':
    unittest.main()
