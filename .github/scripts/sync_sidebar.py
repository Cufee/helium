#!/usr/bin/env python3
"""Merge a Helium release into the fork as a local commit.

Git rebases the sidebar patches: each one is a commit on the few files they touch, first as the
current Helium release has them, then as the new one does. A conflict stops the update and leaves
the files in the work directory. Resolve it there with `git cherry-pick --continue` and rerun with
the same --work.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LOCK = Path('.github/helium.lock.json')
README_MARK = '<!-- Upstream Helium README -->\n'
SOURCE = 'https://raw.githubusercontent.com/chromium/chromium'
PATCH = os.environ.get('PATCH_BIN') or shutil.which('gpatch') or 'patch'
FILE_HEADER = re.compile(r'^--- (\S+).*\n\+\+\+ (\S+).*\n(?=@@ )', re.MULTILINE)


def git(*args, cwd=ROOT):
    """Run git and return what it prints."""
    return subprocess.run(('git', *args), cwd=cwd, check=True, text=True,
                          stdout=subprocess.PIPE).stdout


def show(rev, path):
    """Return the text of a file of this repository at rev."""
    return git('show', f'{rev}:{path}')


def split(patch):
    """Return the part of a patch for each file."""
    headers = list(FILE_HEADER.finditer(patch))
    ends = [header.start() for header in headers[1:]] + [len(patch)]
    files = {}
    for header, end in zip(headers, ends):
        name = header[2] if header[2] != '/dev/null' else header[1]
        path = name.split('/', 1)[1]
        files[path] = files.get(path, '') + patch[header.start():end]
    return files


def apply(patch, tree):
    """Apply a patch as strictly as Helium's builds do."""
    subprocess.run(
        (PATCH, '-p1', '--fuzz=0', '--ignore-whitespace', '--no-backup-if-mismatch', '-s'),
        cwd=tree,
        check=True,
        text=True,
        input=patch)


def commit(tree, message):
    """Commit everything in tree."""
    git('add', '-A', cwd=tree)
    git('commit', '-qm', message, cwd=tree)


def fetch(url, target):
    """Download a file unless Chromium doesn't have it, because a Helium patch creates it."""
    for attempt in range(4):
        try:
            with urllib.request.urlopen(url, timeout=60) as response:
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(response.read())
            return
        except urllib.error.HTTPError as error:
            if error.code == 404:
                return
            if attempt == 3:
                raise
        except OSError:
            if attempt == 3:
                raise
        time.sleep(2**attempt)


def series(text):
    """Return the patches listed in a series file."""
    lines = (line.split(' #')[0].strip() for line in text.splitlines())
    return [line for line in lines if line and not line.startswith('#')]


def write_helium_files(rev, paths, tree):
    """Fill tree with paths as Helium's patches leave them at rev."""
    for child in tree.iterdir():
        if child.name != '.git':
            shutil.rmtree(child) if child.is_dir() else child.unlink()
    version = show(rev, 'chromium_version.txt').strip()
    with ThreadPoolExecutor(16) as pool:
        list(pool.map(lambda path: fetch(f'{SOURCE}/{version}/{path}', tree / path), paths))
    for name in series(show(rev, 'patches/series')):
        files = split(show(rev, f'patches/{name}'))
        if touched := [files[path] for path in paths if path in files]:
            apply(''.join(touched), tree)


def export(rev, order, tree):
    """Return a commit in the format that quilt gives Helium's patches."""
    (tree / '.git/order').write_text(''.join(f'{path}\n' for path in order))
    diff = git('diff',
               '--no-color',
               '--no-ext-diff',
               '--no-renames',
               '--no-indent-heuristic',
               '--diff-algorithm=myers',
               '-O.git/order',
               f'{rev}^',
               rev,
               cwd=tree)
    diff = re.sub(r'^(diff --git |index |new file mode |deleted file mode ).*\n',
                  '',
                  diff,
                  flags=re.MULTILINE)
    return re.sub(r'^(@@ \S+ \S+ @@)( .{1,40})?.*$',
                  lambda match: (match[1] + (match[2] or '')).rstrip(),
                  diff,
                  flags=re.MULTILINE)


def rebase(patches, base, release, tree):
    """Rebase patches from the files of base onto those of release."""
    paths = sorted({path for patch in patches.values() for path in split(patch)})
    git('init', '-q', cwd=tree)
    git('config', 'merge.conflictStyle', 'zdiff3', cwd=tree)
    write_helium_files(base, paths, tree)
    commit(tree, f'Helium {base}')
    git('tag', 'base', cwd=tree)
    for name, patch in patches.items():
        apply(patch, tree)
        commit(tree, name)
    git('tag', 'sidebar', cwd=tree)
    git('checkout', '-q', '--detach', 'base', cwd=tree)
    write_helium_files(release, paths, tree)
    git('add', '-A', cwd=tree)
    git('commit', '-q', '--allow-empty', '-m', f'Helium {release}', cwd=tree)
    git('tag', 'release', cwd=tree)
    if subprocess.run(('git', 'cherry-pick', 'base..sidebar'),
                      cwd=tree,
                      stdout=subprocess.DEVNULL,
                      check=False).returncode:
        print(git('diff', cwd=tree))
        sys.exit(f'Sidebar patches conflict with Helium {release}. Resolve them in {tree}')


def main():
    """Entry point"""
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('lock', type=Path, help='lock file for the new release')
    parser.add_argument('--work', type=Path, help='directory for the rebased files')
    args = parser.parse_args()

    base = json.loads((ROOT / LOCK).read_text())['helium']['commit']
    lock = args.lock.read_text()
    release = json.loads(lock)['helium']['commit']
    if git('status', '--porcelain', '--untracked-files=no'):
        sys.exit('Commit or stash your changes first.')
    old_series = show(base, 'patches/series')
    fork_series = show('HEAD', 'patches/series')
    if git('merge-base', 'HEAD', release).strip() != base or not fork_series.startswith(old_series):
        sys.exit(f'The fork is not based on {base}.')
    if git('diff', '--name-only', '--diff-filter=a', base, 'HEAD', '--', 'patches',
           ':!patches/series'):
        sys.exit("The fork changes Helium's own patches.")

    patches = {
        name: show('HEAD', f'patches/{name}')
        for name in series(fork_series[len(old_series):])
    }
    tree = (args.work or Path(tempfile.mkdtemp())).resolve()
    if not (tree / '.git').exists():
        tree.mkdir(parents=True, exist_ok=True)
        rebase(patches, base, release, tree)
    commits = git('rev-list', '--reverse', 'release..HEAD', cwd=tree).split()
    if len(commits) != len(patches) or git('status', '--porcelain', cwd=tree):
        sys.exit(f'Finish the cherry-pick in {tree} first.')

    subprocess.run(('git', 'merge', '--no-ff', '--no-commit', '-q', release), cwd=ROOT, check=False)
    git('rev-parse', '--verify', 'MERGE_HEAD')
    git('restore', '--source=HEAD', '--staged', '--worktree', '--', '.github')
    git('restore', f'--source={release}', '--staged', '--worktree', '--', 'README.md', 'patches',
        'i18n/source.gen.json')
    for rev, (name, patch) in zip(commits, patches.items()):
        (ROOT / 'patches' / name).write_text(export(rev, split(patch), tree))
    with (ROOT / 'patches/series').open('a') as file:
        file.write(fork_series[len(old_series):])
    intro = show('HEAD', 'README.md').partition(README_MARK)[0]
    (ROOT / 'README.md').write_text(intro + README_MARK + show(release, 'README.md'))
    (ROOT / LOCK).write_text(lock)
    subprocess.run((sys.executable, 'devutils/i18n.py', 'generate'), cwd=ROOT, check=True)
    git('add', 'README.md', 'patches', 'i18n/source.gen.json', str(LOCK))
    if conflicts := git('diff', '--name-only', '--diff-filter=U'):
        sys.exit(f'Resolve and commit the merge of Helium {release}:\n{conflicts}')
    for check in ('i18n_lint.py', 'lint.py', 'validate_config.py'):
        subprocess.run((sys.executable, f'devutils/{check}'), cwd=ROOT, check=True)
    git('commit', '-qm', f'merge: update to Helium {json.loads(lock)["helium"]["tag"]}')
    if not args.work:
        shutil.rmtree(tree)


if __name__ == '__main__':
    main()
