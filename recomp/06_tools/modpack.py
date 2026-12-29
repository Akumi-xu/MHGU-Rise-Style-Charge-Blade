from contextlib import contextmanager, ExitStack
from pathlib import Path
import stat
import tempfile
import hashlib
import os
import zipfile

def _file_state(path):
    try:
        info = path.lstat()
    except FileNotFoundError:
        return None
    if not stat.S_ISREG(info.st_mode) or getattr(info, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
        raise ValueError(f'Unexpected output type: {path}')
    return info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns


@contextmanager
def staged_zips(paths, *, replace_existing=False):
    """Finish all archives before exposing new names. Only a single file can replace an old one."""
    paths = [Path(p).absolute() for p in paths]
    if not paths or len(set(paths)) != len(paths) or (replace_existing and len(paths) != 1):
        raise ValueError('Expected distinct ZIP destinations')
    before = {p: _file_state(p) for p in paths}
    for path, state in before.items():
        if state is not None and not replace_existing:
            raise FileExistsError(path)
    temps = {}
    published = {}
    try:
        with ExitStack() as stack:
            streams = []
            for path in paths:
                path.parent.mkdir(parents=True, exist_ok=True)
                stream = stack.enter_context(tempfile.NamedTemporaryFile(
                    dir=path.parent, prefix='.mhgu-', suffix='.part', delete=False))
                tmp = Path(stream.name)
                temps[path] = (tmp, _file_state(tmp)[:2])
                streams.append(stream)
            yield streams

        for path, (tmp, identity) in temps.items():
            state = _file_state(tmp)
            if not state or state[:2] != identity or not state[2]:
                raise RuntimeError(f'Missing, empty or changed staged archive: {tmp}')
            if _file_state(path) != before[path]:
                raise FileExistsError(f'Destination changed during packaging: {path}')
            if replace_existing:
                os.replace(tmp, path)
            else:
                if os.name == 'nt':
                    os.rename(tmp, path)  # Windows rename never replaces an existing file.
                else:
                    os.link(tmp, path)    # Exclusive publication on POSIX.
                published[path] = state
    except BaseException:
        for path, state in published.items():
            if _file_state(path) != state:
                raise RuntimeError(f'Cannot roll back changed output: {path}')
            path.unlink()
        raise
    finally:
        for tmp, identity in temps.values():
            state = _file_state(tmp)
            if state and state[:2] == identity:
                tmp.unlink()
