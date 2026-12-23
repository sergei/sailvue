"""What the narration scripts tell the user: plain text in a terminal, or with --progress-json one JSON object a
line for sailvue (gui/NarrationRunner). Lines that aren't JSON objects are only log text to sailvue.

    {"type": "progress", "text": "...", "percent": 40}     percent is missing when it isn't known
    {"type": "warning", "text": "..."}                     goes on, but the user should see it
    {"type": "error", "text": "..."}                       the script stops
    {"type": "result", ...}                                what was made, by the script's own keys
"""
import json
import sys


class Progress:
    def __init__(self, as_json=False):
        self.as_json = as_json

    def _emit(self, kind, **kw):
        print(json.dumps({'type': kind, **kw}, ensure_ascii=False), flush=True)

    def step(self, text, percent=None):
        if self.as_json:
            self._emit('progress', text=text, **({} if percent is None else {'percent': round(percent)}))
        else:
            print(text)

    def warning(self, text):
        if self.as_json:
            self._emit('warning', text=text)
        else:
            print('  check:', text)

    def result(self, **kw):
        if self.as_json:
            self._emit('result', **kw)

    def error(self, text):
        if self.as_json:
            self._emit('error', text=text)
        else:
            print(text, file=sys.stderr)


def add_argument(parser):
    parser.add_argument('--progress-json', action='store_true', help='Report progress as JSON lines, for sailvue')


def run(main, argv):
    """Runs main(argv) and exits. With --progress-json, whatever stops it is reported as an error line."""
    progress = Progress('--progress-json' in argv)
    try:
        main(argv)
    except SystemExit as e:
        if isinstance(e.code, str):
            progress.error(e.code)
            sys.exit(1)
        raise
    except Exception as e:
        if not progress.as_json:
            raise
        import traceback
        traceback.print_exc()   # stderr: the log
        progress.error(f'{type(e).__name__}: {e}')
        sys.exit(1)
