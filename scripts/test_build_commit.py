import os
import tempfile
import unittest

import build_commit


def fake_git(answer):
    return lambda _root, *_args: answer


class CommitString(unittest.TestCase):
    def test_gits_answer_is_the_commit(self):
        self.assertEqual(build_commit.commit_string('.', fake_git('bd53db5\n')), 'bd53db5')
        self.assertEqual(build_commit.commit_string('.', fake_git('bd53db5+\n')), 'bd53db5+')

    def test_no_git_is_unknown(self):
        self.assertEqual(build_commit.commit_string('.', fake_git(None)), build_commit.UNKNOWN)
        self.assertEqual(build_commit.commit_string('.', fake_git('\n')), build_commit.UNKNOWN)

    def test_no_tag_reaches_the_commit(self):
        seen = []
        build_commit.commit_string('.', lambda _root, *args: seen.append(args) or 'bd53db5\n')
        self.assertEqual(len(seen), 1)
        self.assertIn('--always', seen[0])
        self.assertEqual(seen[0][-2:], ('--exclude', '*'))

    def test_this_checkout_answers(self):
        root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        got = build_commit.commit_string(root)
        self.assertRegex(got, r'^([0-9a-f]{7,}\+?|unknown)$')


class Header(unittest.TestCase):
    def test_defines_the_commit(self):
        self.assertIn('#define CB_BUILD_COMMIT "bd53db5+"\n', build_commit.header_text('bd53db5+'))

    def test_written_once_for_one_commit(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, 'sub', 'build_commit.h')
            text = build_commit.header_text('bd53db5')
            self.assertTrue(build_commit.write_if_changed(path, text))
            self.assertFalse(build_commit.write_if_changed(path, text))
            self.assertTrue(build_commit.write_if_changed(path, build_commit.header_text('0000000')))
            with open(path, encoding='utf-8', newline='') as fh:
                self.assertEqual(fh.read(), build_commit.header_text('0000000'))


if __name__ == '__main__':
    unittest.main()
