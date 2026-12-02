"""check_setup_callers' suite: python -m unittest discover -s scripts -p "test_*.py"."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_setup_callers import check  # noqa: E402

LISTED = {
    'src/appMaintenance.cpp': 'return requestSetupEntry(SetupAuthority::HostCommand, millis()) ? kMaintOk : kMaintLate;',
    'src/devButton.cpp': 'requestSetupEntry(SetupAuthority::LocalButton, now);',
    'src/setupEntryService.cpp': ('SetupEntry gEntry;\n'
                                      'bool requestSetupEntry(SetupAuthority a, uint32_t now)\n'
                                      'requestSetupEntry(SetupAuthority::TransmitterGesture, now);'),
    'src/setupEntryService.h': 'bool requestSetupEntry(SetupAuthority a, uint32_t now);',
}


def found(extra=None):
    """Findings for the listed sites with `extra` added or replacing files."""
    texts = dict(LISTED)
    texts.update(extra or {})
    return [w for _, _, w in check(texts)]


class CheckSetupCallers(unittest.TestCase):
    def test_the_three_listed_requests_are_clean(self):
        self.assertEqual(found(), [])

    def test_a_request_from_anywhere_else_is_found(self):
        for path in ('src/web/api_config.cpp', 'lib/camera/Pairing.cpp', 'spike/addr_confirm.cpp'):
            self.assertTrue(found({path: 'requestSetupEntry(SetupAuthority::LocalButton, now);'}), path)

    def test_a_listed_file_asking_as_another_authority_is_found(self):
        texts = {'src/devButton.cpp': 'requestSetupEntry(SetupAuthority::LocalButton, now);\n'
                                          'requestSetupEntry(SetupAuthority::HostCommand, now);'}
        self.assertTrue(found(texts))

    def test_an_authority_in_a_variable_or_a_pointer_taken_is_found(self):
        for line in ('requestSetupEntry(authority, now);', 'auto f = &requestSetupEntry;',
                     'gMaint.onSetup(requestSetupEntry);',
                     'bool requestSetupEntry(SetupAuthority a, uint32_t now);'):
            self.assertTrue(found({'src/web/api.cpp': line}), line)

    def test_a_listed_site_gone_or_doubled_is_found(self):
        self.assertTrue(found({'src/devButton.cpp': 'return SetupButton::kSampleMs;'}))
        self.assertTrue(found({'src/devButton.cpp': 'requestSetupEntry(SetupAuthority::LocalButton, a);\n'
                                                        'requestSetupEntry(SetupAuthority::LocalButton, b);'}))

    def test_a_setup_entry_held_outside_the_service_is_found(self):
        for line in ('static SetupEntry gOther;', 'SetupEntry e;', 'auto *p = new SetupEntry();'):
            self.assertTrue(found({'src/diagService.cpp': line}), line)
        self.assertEqual(found({'test/test_x/test_x.cpp': 'SetupEntry e;'}), [])
        # The SITL harness drives the shipped machine as a suite does, and it
        # alone under host/ -- a second host tool holding one is a finding.
        self.assertEqual(found({'host/host_fcsitl.cpp': 'SetupEntry entry;'}), [])
        self.assertEqual(len(found({'host/host_fclink.cpp': 'SetupEntry entry;'})), 1)
        self.assertEqual(found({'lib/Setup/SetupFeedback.cpp': 'void f(SetupEntry &e, SetupEntry::State s);'}),
                         [])

    def test_comments_are_not_code(self):
        self.assertEqual(found({'src/web/api.cpp': '// requestSetupEntry(SetupAuthority::LocalButton, now);\n'
                                                       '/* SetupEntry e; */'}), [])


if __name__ == '__main__':
    unittest.main()
