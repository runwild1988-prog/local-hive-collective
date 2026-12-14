"""Export verification regressions, using disposable copies and Git repositories."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class ReleaseInputsTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='stinger-input-test-')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        manifest = json.loads((ROOT / 'RELEASE-INPUTS.json').read_text())
        for name in [r['path'] for r in manifest['files']] + ['RELEASE-INPUTS.json']:
            dest = self.root / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / name, dest)

    def run_check(self):
        return subprocess.run(['/usr/bin/python3', '-I', str(self.root / 'bin/release-inputs.py')],
                              capture_output=True, text=True)

    def assert_rejected(self, text):
        result = self.run_check()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(text, result.stderr)
        self.assertEqual(result.stdout, '')

    def git(self, *args):
        subprocess.run(['git', '-C', str(self.root), *args], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)

    def commit_fixture(self):
        self.git('init', '-q')
        self.git('add', '.')
        self.git('-c', 'user.name=Fixture', '-c', 'user.email=fixture@example.invalid',
                 '-c', 'commit.gpgsign=false', 'commit', '-qm', 'Reviewed inputs')

    def test_clean_export_and_checkout(self):
        self.assertEqual(self.run_check().returncode, 0)
        self.commit_fixture()
        result = self.run_check()
        self.assertEqual(result.returncode, 0, result.stderr)
        rows = json.loads(result.stdout)['files']
        self.assertEqual(len(rows), len({r['path'] for r in rows}))
        self.assertIn('RELEASE-INPUTS.json', {r['path'] for r in rows})
        self.assertFalse(any(r['path'].startswith('personal/') for r in rows))

    def test_private_compatibility_cannot_be_exported(self):
        path = self.root / 'personal/profile.cpp'
        path.parent.mkdir()
        data = b'// personal compatibility fixture\n'
        path.write_bytes(data)
        manifest_path = self.root / 'RELEASE-INPUTS.json'
        manifest = json.loads(manifest_path.read_text())
        manifest['files'].append({'path': 'personal/profile.cpp', 'bytes': len(data),
                                  'sha256': hashlib.sha256(data).hexdigest()})
        manifest_path.write_text(json.dumps(manifest))
        self.assert_rejected('invalid or duplicate')

    def test_changed_pinned_file(self):
        with (self.root / 'src/main.cpp').open('a') as f:
            f.write('\n// changed after review\n')
        self.assert_rejected('changed since reviewed')

    def test_stray_source_and_hidden_data(self):
        for name in ('src/unreviewed.cpp', 'share/.private-data'):
            with self.subTest(name=name):
                path = self.root / name
                path.write_text('unreviewed')
                self.assert_rejected('unlisted input')
                path.unlink()

    def test_symlink_file_and_directory(self):
        path = self.root / 'src/main.cpp'
        saved = self.root / 'saved.cpp'
        path.rename(saved)
        path.symlink_to(saved)
        self.assert_rejected('symlink input')
        path.unlink()
        saved.rename(path)
        (self.root / 'share/extra').symlink_to(self.root / 'src', target_is_directory=True)
        self.assert_rejected('unreviewed symlink')

    def test_untracked_file_outside_source(self):
        self.commit_fixture()
        (self.root / 'personal-note').write_text('not for export')
        self.assert_rejected('dirty or untracked')

    def test_dirty_and_staged_manifest(self):
        self.commit_fixture()
        path = self.root / 'RELEASE-INPUTS.json'
        path.write_text(path.read_text() + '\n')
        self.assert_rejected('dirty or untracked')
        self.git('add', 'RELEASE-INPUTS.json')
        self.assert_rejected('dirty or untracked')

    def test_ignored_stray_source(self):
        self.commit_fixture()
        (self.root / '.git/info/exclude').write_text('src/stray.cpp\n')
        (self.root / 'src/stray.cpp').write_text('ignored by Git, still rejected')
        self.assert_rejected('unlisted input')

    def test_duplicate_and_traversal(self):
        path = self.root / 'RELEASE-INPUTS.json'
        original = json.loads(path.read_text())
        for name in (original['files'][0]['path'], '../outside'):
            manifest = json.loads(json.dumps(original))
            manifest['files'].append({'path': name, 'bytes': 0, 'sha256': hashlib.sha256(b'').hexdigest()})
            path.write_text(json.dumps(manifest))
            self.assert_rejected('invalid or duplicate')


if __name__ == '__main__':
    unittest.main()
