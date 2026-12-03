"""Locate assets named in pre-migration reports without rewriting evidence."""
from pathlib import Path
import os

ROOT = Path(os.environ.get('MHGU_WORLD_RUNTIME_ROOT', Path(__file__).resolve().parents[3])).resolve()


def recorded_path(value):
    text = str(value).replace('\\', '/')
    for old, destination in (
        ('C:/gumod', ROOT),
        ('C:/Users/Administrator/.codex/worktrees/8afe/gumod', ROOT),
        ('D:/AAAGPT/MHGU-MOD/worktrees/8afe/gumod', ROOT),
        ('D:/MHW_extract', ROOT / '04_assets/MHW_extract'),
    ):
        if text.casefold() == old.casefold():
            return destination
        if text.casefold().startswith(old.casefold() + '/'):
            return destination / text[len(old) + 1:]
    return Path(value)
