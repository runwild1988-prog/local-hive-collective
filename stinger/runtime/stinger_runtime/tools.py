"""Tools the person's model may use, only when the person switched them on, and only inside the folders they granted.

Reading (list, read, search) works on its own; writing and changing files asks the person first, in the window, every time, showing
the whole new file or the whole change (anything too big to show in full is refused, not shortened).

Folder boundary: a path is followed to where it really is, and every file or folder is then opened without following a last link and
checked again by where the open file really is (/proc/self/fd), so a link swapped in between the check and the open cannot lead
outside. Writes go to a new randomly named file created in the checked folder (never following a link), and are refused if the file
changed while the person was deciding.

Only plain files are read: a named pipe, device or socket is refused without waiting on it, and a line is read with a limit, so a
file with no line breaks is never taken into memory whole.
"""
import difflib
import fnmatch
import json
import os
import secrets
import stat

MOST_READ, MOST_LIST, MOST_HITS, MOST_FILES, MOST_WRITE, MOST_REVIEW = 200_000, 500, 200, 3000, 2_000_000, 100_000
MOST_LINE, MOST_SEARCHED = 100_000, 20_000_000     # letters of one line looked through by search; bytes of one file it searches
NOFOLLOW = os.O_NOFOLLOW | os.O_CLOEXEC

TOOLS = {
    'list_dir': ('List what is in a folder (one of the folders the person shared, or inside one).',
                 {'path': 'The folder: a full path, or a path relative to the first shared folder.'}, ['path'], ''),
    'read_file': ('Read a text file in a shared folder. Long files: give start_line to read on.',
                  {'path': 'The file.', 'start_line': 'Line to start at (1 for the beginning).'}, ['path'], ''),
    'search_files': ('Find files in a shared folder whose text contains some words (case does not matter).',
                     {'folder': 'Where to look.', 'text': 'The words to look for.', 'names': 'Only file names like this, e.g. *.md (optional).'},
                     ['folder', 'text'], ''),
    'write_file': ('Write a text file in a shared folder (a new one, or replace one). The person is asked first.',
                   {'path': 'The file.', 'content': 'The whole text of the file.'}, ['path', 'content'], 'always'),
    'edit_file': ('Change part of a text file in a shared folder: old_text, found exactly once, becomes new_text. The person is asked first.',
                  {'path': 'The file.', 'old_text': 'The exact text now in the file.', 'new_text': 'What it becomes.'},
                  ['path', 'old_text', 'new_text'], 'always'),
}
TITLES = {'list_dir': 'Look in folders', 'read_file': 'Read files', 'search_files': 'Search inside files', 'write_file': 'Write files',
          'edit_file': 'Change files'}


def schemas():
    """The tool descriptions the model is given (the only thing besides the conversation it is sent when tools are on)."""
    return [{'type': 'function', 'function': {'name': n, 'description': d, 'parameters': {
        'type': 'object', 'properties': {k: {'type': 'string', 'description': v} for k, v in props.items()}, 'required': req}}}
        for n, (d, props, req, _) in TOOLS.items()]


def catalog():
    return [{'name': n, 'title': TITLES[n], 'group': 'Files', 'private': False, 'asks': TOOLS[n][3]} for n in TOOLS]


class Refused(Exception):
    pass


def lines(fh, most):
    """(number, line without its end, cut) for each line of fh. A line longer than most letters is cut there and the rest of it
    is skipped in pieces without being kept, so memory stays bounded however the file is laid out."""
    n = 0
    while True:
        piece = fh.readline(most + 1)
        if not piece:
            return
        n += 1
        cut = len(piece) > most and not piece.endswith('\n')
        if cut:
            piece = piece[:most]
            while True:
                rest = fh.readline(65536)
                if not rest or rest.endswith('\n'):
                    break
        yield n, piece.rstrip('\n'), cut


class Tools:
    """folders: the granted folders (real paths). ask(summary) -> True/False: the person's answer in the window."""

    def __init__(self, folders, ask):
        self.folders = [os.path.realpath(f) for f in folders if os.path.isdir(f)]
        self.ask = ask

    def _inside(self, real):
        return any(real == f or real.startswith(f + os.sep) for f in self.folders)

    def _where(self, path, must_exist=True):
        if not isinstance(path, str) or not path.strip() or '\0' in path:
            raise Refused('give a path')
        if not self.folders:
            raise Refused('no folders are shared with tools')
        p = os.path.expanduser(path.strip())
        if not os.path.isabs(p):
            p = os.path.join(self.folders[0], p)
        real = os.path.realpath(p)
        if not self._inside(real):
            raise Refused(f'{path} is outside the shared folders ({", ".join(self.folders)})')
        if must_exist and not os.path.exists(real):
            raise Refused(f'{path} does not exist')
        return real

    def run(self, name, args):
        """The result as text for the model. Never raises: a refusal or error is text too."""
        if name not in TOOLS:
            return f'REFUSED: there is no tool called {name}'
        if not isinstance(args, dict):
            return 'REFUSED: arguments must be an object'
        missing = [k for k in TOOLS[name][2] if not isinstance(args.get(k), str)]
        if missing:
            return 'REFUSED: missing ' + ', '.join(missing)
        try:
            return getattr(self, name)(**{k: v for k, v in args.items() if k in TOOLS[name][1]})
        except Refused as e:
            return f'REFUSED: {e}'
        except (OSError, UnicodeDecodeError, ValueError) as e:
            return f'ERROR: {type(e).__name__}: {e}'

    def _checked(self, fd):
        """fd, if what it really is lies inside a shared folder; otherwise it is closed and refused."""
        real = os.path.realpath(f'/proc/self/fd/{fd}')
        if not self._inside(real):
            os.close(fd)
            raise Refused('that leads outside the shared folders')
        return fd

    def _open(self, real, flags=os.O_RDONLY, dir_fd=None):
        try:
            return self._checked(os.open(real, flags | NOFOLLOW, dir_fd=dir_fd))
        except OSError as e:
            if e.errno in (40, 20):                             # ELOOP / ENOTDIR: the last part is a link (or no longer a folder)
                raise Refused('that is a shortcut (link), or was swapped for one; not followed') from None
            raise

    def _open_file(self, real, dir_fd=None):
        """(fd, stat) of a plain file opened for reading. Anything else is refused, and opening never waits (O_NONBLOCK): a named
        pipe would otherwise wait for a writer forever, in a system call Stop cannot reach."""
        try:
            if not stat.S_ISREG(os.stat(real, dir_fd=dir_fd, follow_symlinks=False).st_mode):
                raise Refused('that is not a plain file')
        except FileNotFoundError:
            raise Refused('that file is no longer there') from None
        fd = self._open(real, os.O_RDONLY | os.O_NONBLOCK, dir_fd=dir_fd)
        st = os.fstat(fd)
        if not stat.S_ISREG(st.st_mode):
            os.close(fd)
            raise Refused('that is not a plain file')
        os.set_blocking(fd, True)
        return fd, st

    def list_dir(self, path):
        d = self._where(path)
        fd = self._open(d, os.O_RDONLY | os.O_DIRECTORY)
        rows = []
        try:
            with os.scandir(fd) as it:
                entries = sorted(it, key=lambda e: e.name.lower())[:MOST_LIST]
            for e in entries:
                kind = 'folder' if e.is_dir(follow_symlinks=False) else ('link' if e.is_symlink() else 'file')
                size = e.stat(follow_symlinks=False).st_size if kind == 'file' else ''
                rows.append(f'{kind}\t{e.name}\t{size}')
        finally:
            os.close(fd)
        return f'{d}\n' + ('\n'.join(rows) if rows else '(empty)')

    def read_file(self, path, start_line='1'):
        f = self._where(path)
        if not os.path.isfile(f):
            raise Refused(f'{path} is not a file')
        try:
            start = max(1, int(start_line or 1))
        except ValueError:
            start = 1
        out, size = [], 0
        with os.fdopen(self._open_file(f)[0], encoding='utf-8', errors='replace') as fh:
            for n, line, cut in lines(fh, MOST_READ):
                if n < start:
                    continue
                if size + len(line) > MOST_READ:
                    out.append(f'... (more from line {n}; read on with start_line={n})')
                    break
                out.append(line + (f' ... (line {n} goes on; only its first {MOST_READ:,} letters can be read)' if cut else ''))
                size += len(line) + 1
        return '\n'.join(out) if out else '(nothing from that line on)'

    def search_files(self, folder, text, names=''):
        d = self._where(folder)
        if not os.path.isdir(d):
            raise Refused(f'{folder} is not a folder')
        words, hits, seen, big = text.lower(), [], 0, 0
        for root, dirs, files in os.walk(d, followlinks=False):
            dirs[:] = [x for x in dirs if not x.startswith('.')]
            for name in files:
                if names and not fnmatch.fnmatch(name, names):
                    continue
                seen += 1
                if seen > MOST_FILES or len(hits) >= MOST_HITS:
                    return '\n'.join(hits + [f'... (stopped after {seen - 1} files; narrow it down)'])
                p = os.path.join(root, name)
                try:
                    fd, st = self._open_file(p)
                    if st.st_size > MOST_SEARCHED:
                        os.close(fd)
                        big += 1
                        continue
                    with os.fdopen(fd, encoding='utf-8', errors='strict') as fh:
                        for n, line, _ in lines(fh, MOST_LINE):
                            if words in line.lower():
                                hits.append(f'{p}:{n}: {line.strip()[:200]}')
                                if len(hits) >= MOST_HITS:
                                    break
                except (UnicodeDecodeError, OSError, Refused):
                    continue
        note = [f'({big} files over {MOST_SEARCHED // 1_000_000} MB were not searched)'] if big else []
        return '\n'.join(hits + note) if hits else '\n'.join(['nothing found'] + note)

    # ---- changing files ----
    def _now(self, dfd, name):
        """(the file's bytes, its mode), or (None, None) if there is none; refused if it is a link or not a plain file."""
        try:
            st = os.stat(name, dir_fd=dfd, follow_symlinks=False)
        except FileNotFoundError:
            return None, None
        if stat.S_ISLNK(st.st_mode):
            raise Refused('that is a shortcut (link); not written')
        if not stat.S_ISREG(st.st_mode):
            raise Refused('that is not a plain file')
        if st.st_size > MOST_WRITE:
            raise Refused('that file is too big to change here')
        fd, st = self._open_file(name, dir_fd=dfd)
        with os.fdopen(fd, 'rb') as fh:
            return fh.read(MOST_WRITE + 1), stat.S_IMODE(st.st_mode)

    def _folder_of(self, f):
        d, name = os.path.split(f)
        return self._open(d, os.O_RDONLY | os.O_DIRECTORY), name

    def _commit(self, f, content, before):
        """Write content to f, only if f is still exactly as it was when the person was asked (before: bytes, or None for no file)."""
        dfd, name = self._folder_of(f)
        try:
            now, mode = self._now(dfd, name)
            if now != before:
                raise Refused('the file changed while you were deciding; nothing was written. Ask again to see the new change')
            tmp = f'.{name}.{secrets.token_hex(8)}.stinger-tmp'
            tfd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_EXCL | NOFOLLOW, mode if mode is not None else 0o666, dir_fd=dfd)
            try:
                with os.fdopen(tfd, 'w', encoding='utf-8') as fh:
                    fh.write(content)
                    fh.flush()
                    os.fsync(fh.fileno())
                os.replace(tmp, name, src_dir_fd=dfd, dst_dir_fd=dfd)
            except BaseException:
                try:
                    os.unlink(tmp, dir_fd=dfd)
                except OSError:
                    pass
                raise
        finally:
            os.close(dfd)

    def _review(self, text):
        if len(text) > MOST_REVIEW:
            raise Refused(f'that change is too big to show the person in full ({len(text):,} letters; at most {MOST_REVIEW:,}). '
                          'Make it in smaller steps')
        return text

    def write_file(self, path, content):
        f = self._where(path, must_exist=False)
        if os.path.isdir(f):
            raise Refused(f'{path} is a folder')
        if not os.path.isdir(os.path.dirname(f)):
            raise Refused('its folder does not exist')
        if len(content.encode()) > MOST_WRITE:
            raise Refused('that is too big for one file')
        dfd, name = self._folder_of(f)
        try:
            before, _ = self._now(dfd, name)
        finally:
            os.close(dfd)
        if before is None:
            show = self._review(f'Create {f} with this text ({len(content):,} letters)?\n\n{content}')
        else:
            old = before.decode('utf-8', 'replace').splitlines(keepends=True)
            diff = ''.join(difflib.unified_diff(old, content.splitlines(keepends=True), f'{name} (now)', f'{name} (new)'))
            show = self._review(f'Replace {f}? The whole change:\n\n{diff or "(no change)"}')
        if not self.ask(show):
            return 'REFUSED: the person said no'
        self._commit(f, content, before)
        return f'{"created" if before is None else "replaced"} {f}'

    def edit_file(self, path, old_text, new_text):
        f = self._where(path)
        dfd, name = self._folder_of(f)
        try:
            before, _ = self._now(dfd, name)
        finally:
            os.close(dfd)
        if before is None:
            raise Refused(f'{path} does not exist')
        text = before.decode('utf-8')
        count = text.count(old_text) if old_text else 0
        if count != 1:
            raise Refused(f'old_text is in the file {count} times; it must be there exactly once')
        new = text.replace(old_text, new_text, 1)
        diff = ''.join(difflib.unified_diff(text.splitlines(keepends=True), new.splitlines(keepends=True), f'{name} (now)', f'{name} (new)'))
        if not self.ask(self._review(f'Change {f}? The whole change:\n\n{diff}')):
            return 'REFUSED: the person said no'
        self._commit(f, new, before)
        return f'changed {f}'


def parse_arguments(raw):
    """Tool-call arguments as a dict: OpenAI servers send a JSON string, Ollama an object."""
    if isinstance(raw, dict):
        return raw
    if not isinstance(raw, (str, bytes)):
        return {}                                       # a list or a number from a confused model: no arguments, so the tool says what is missing
    try:
        d = json.loads(raw or '{}')
        return d if isinstance(d, dict) else {}
    except ValueError:
        return {}
