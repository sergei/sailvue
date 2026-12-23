"""What the narration scripts still need on this computer, for sailvue's Tools > Options > Narration.

    .venv/bin/python check_setup.py [--progress-json]

Free of charge: it asks Claude only for its list of models, and ElevenLabs nothing.
"""
import argparse
import importlib.util
import os
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE)]
import script_progress  # noqa: E402


def missing_packages():
    return [m for m in ('anthropic', 'numpy', 'requests', 'mutagen') if importlib.util.find_spec(m) is None]


def claude_problem():
    """Why Claude can't be used, or None."""
    try:
        import anthropic
        anthropic.Anthropic(timeout=20, max_retries=1).models.list(limit=1)
    except Exception as e:
        return f'Claude: {str(e).splitlines()[0][:200] if str(e) else type(e).__name__}. ' \
               f'Run "ant auth login" in a terminal'
    return None


def problems():
    packages = missing_packages()
    if packages:
        yield (f'Python packages missing: {", ".join(packages)}. Run "{sys.executable} -m pip install -r '
               f'{HERE / "requirements.txt"}"')
    for tool in ('ffmpeg', 'ffprobe'):
        if not shutil.which(tool):
            yield f'{tool} not found: run "brew install ffmpeg"'
    sys.path.insert(0, str(HERE / 'narrative'))
    import weather
    if not os.path.exists(weather.find_wgrib2()):
        yield 'wgrib2 not found: the narration will have no wind forecast'
    if not os.environ.get('ELEVENLABS_API_KEY', '').strip() and not (HERE / 'elevenlabs' / 'elevenlabs-key.txt').exists():
        yield 'No ElevenLabs API key'
    if 'anthropic' not in packages:
        p = claude_problem()
        if p:
            yield p


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    script_progress.add_argument(ap)
    progress = script_progress.Progress(ap.parse_args(argv).progress_json)
    progress.step('Checking')
    found = list(problems())
    for p in found:
        progress.warning(p)
    progress.step('Everything is in place' if not found else f'{len(found)} to fix', 100)
    progress.result(problems=len(found))


if __name__ == '__main__':
    script_progress.run(main, sys.argv[1:])
