#!/usr/bin/env python3
"""Verify committed public inputs; print the pinned export list, never discover it."""
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import stat
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = 'RELEASE-INPUTS.json'


def verify(root=ROOT):
    manifest_path = root / MANIFEST
    if manifest_path.is_symlink():
        raise ValueError('release manifest is a symlink')
    manifest = json.loads(manifest_path.read_text())
    if manifest.get('format') != 1 or not manifest.get('files'):
        raise ValueError('invalid or empty release manifest')
    names = set()
    for row in manifest['files']:
        name = row['path']
        relative = PurePosixPath(name)
        if (not name or relative.is_absolute() or '..' in relative.parts
                or str(relative) != name or name in names or name == MANIFEST
                or relative.parts[0] == 'personal'):
            raise ValueError(f'invalid or duplicate input: {name}')
        names.add(name)
        path = root / name
        if any((root / Path(*relative.parts[:i])).is_symlink()
               for i in range(1, len(relative.parts) + 1)):
            raise ValueError(f'symlink input: {name}')
        if not stat.S_ISREG(path.stat().st_mode):
            raise ValueError(f'not a regular file: {name}')
        digest = row['sha256']
        if not re.fullmatch('[a-f0-9]{64}', digest):
            raise ValueError(f'invalid pinned digest: {name}')
        data = path.read_bytes()
        if len(data) != row['bytes'] or hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f'changed since reviewed: {name}')
    checkout = (root / '.git').exists()
    # Scan only to reject additions, never to add files to the export list.
    for folder in ('src', 'plugin', 'share'):
        for path in (root / folder).rglob('*'):
            name = path.relative_to(root).as_posix()
            if path.is_symlink():
                raise ValueError(f'unreviewed symlink: {name}')
            if path.is_file() and name not in names:
                raise ValueError(f'unlisted input: {name}')
    if checkout:
        status = subprocess.check_output(
            ['git', '-C', str(root), 'status', '--porcelain', '--untracked-files=all'])
        if status:
            raise ValueError('checkout has dirty or untracked files; review and commit before exporting')
        for name in sorted(names | {MANIFEST}):
            subprocess.run(['git', '-C', str(root), 'ls-files', '--error-unmatch', '--', name],
                           check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    # The manifest cannot hash itself. Its bytes are pinned by the outer export
    # and its committed Git revision; every other input above has a stored hash.
    raw = manifest_path.read_bytes()
    manifest['files'].append({'path': MANIFEST, 'bytes': len(raw),
                              'sha256': hashlib.sha256(raw).hexdigest()})
    return manifest


if __name__ == '__main__':
    try:
        print(json.dumps(verify(), indent=2))
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        sys.exit(f'Public source verification failed: {error}')
