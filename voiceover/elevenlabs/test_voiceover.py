"""Tests of make_voiceover.py with no network and no ffmpeg: python -m unittest test_voiceover (in this folder)."""
import contextlib
import io
import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import make_voiceover as mv

SRT = '''1
00:00:01,000 --> 00:00:03,000
[Shirley]: Hello Joe.

2
00:00:03,500 --> 00:00:05,000
[Joe]: Aye!

3
00:00:09,000 --> 00:00:10,000
[Shirley]: Goodbye.
'''


class Response:
    def __init__(self, status=200, body=b'mp3', detail=None):
        self.status_code, self.content, self.text = status, body, str(detail)
        self._detail = detail

    def json(self):
        return {'detail': self._detail}


class VoiceoverTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = Path(tmp.name)
        self.srt = self.dir / 'take1-narrative.srt'
        self.srt.write_text(SRT, encoding='utf-8')
        self.calls = []       # (voice id, text) of each paid request
        self.answer = lambda text: Response()
        for target, value in ((mv.requests, {'post': self.post}),
                              (mv, {'MP3': lambda f: mock.Mock(info=mock.Mock(length=2.0))})):
            p = mock.patch.multiple(target, **value)
            p.start()
            self.addCleanup(p.stop)
        env = mock.patch.dict(os.environ, {'ELEVENLABS_API_KEY': 'test-key'})
        env.start()
        self.addCleanup(env.stop)

    def post(self, url, json, headers, timeout):
        self.assertEqual(headers['xi-api-key'], 'test-key')
        self.calls.append((url.rsplit('/', 1)[1], json['text']))
        return self.answer(json['text'])

    def run_it(self):
        """(exit code, JSON lines by type)"""
        out, code = io.StringIO(), 0
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
            try:
                mv.script_progress.run(mv.main, ['--srt-name', str(self.srt), '--output-dir', str(self.dir),
                                                 '--no-normalize', '--progress-json'])
            except SystemExit as e:
                code = e.code
        events = {}
        for line in out.getvalue().splitlines():
            if line.startswith('{'):
                e = json.loads(line)
                events.setdefault(e['type'], []).append(e)
        return code, events

    def mp3s(self):
        return sorted(f.name[:f.name.rindex('-')] for f in self.dir.glob('*.mp3'))

    def test_makes_the_voices_and_the_adjusted_srt(self):
        code, events = self.run_it()
        self.assertEqual(code, 0)
        self.assertEqual(self.calls, [(mv.VOICE_IDS['Shirley'], 'Hello Joe.'), (mv.VOICE_IDS['Joe'], 'Aye!'),
                                      (mv.VOICE_IDS['Shirley'], 'Goodbye.')])
        self.assertEqual(self.mp3s(), ['001-Hello_Joe', '002-Aye', '003-Goodbye'])
        adjusted = (self.dir / 'take1-narrative_adjusted.srt').read_text()
        self.assertIn('00:00:03,500 --> 00:00:05,500\n[Joe]: Aye!\n', adjusted)   # As long as its audio
        self.assertEqual(events['result'][0]['newLines'], 3)
        self.assertEqual(events['progress'][-1]['percent'], 100)

    def test_pays_only_for_edited_lines(self):
        self.run_it()
        self.calls.clear()
        self.srt.write_text(SRT.replace('Goodbye.', 'Farewell.'))
        _, events = self.run_it()
        self.assertEqual([t for _, t in self.calls], ['Farewell.'])
        self.assertEqual(events['result'][0]['newLines'], 1)
        self.assertEqual(self.mp3s(), ['001-Hello_Joe', '002-Aye', '003-Farewell'])
        self.assertEqual(len(list((self.dir / 'orphans').iterdir())), 1)

    def test_a_failed_line_does_not_stop_the_others(self):
        self.answer = lambda text: Response(500, detail={'message': 'busy'}) if text == 'Aye!' else Response()
        code, events = self.run_it()
        self.assertEqual(code, 1)
        self.assertEqual(self.mp3s(), ['001-Hello_Joe', '003-Goodbye'])
        self.assertIn('line 2: ElevenLabs error 500: busy', events['warning'][0]['text'])
        self.assertIn('1 of 3 lines have no voice (2)', events['error'][0]['text'])
        self.assertFalse((self.dir / 'take1-narrative_adjusted.srt').exists())
        self.answer = lambda text: Response()     # The next run asks only for that line
        self.calls.clear()
        self.assertEqual(self.run_it()[0], 0)
        self.assertEqual([t for _, t in self.calls], ['Aye!'])

    def test_no_credits_stops_at_once(self):
        self.answer = lambda text: Response(401, detail={'message': 'quota exceeded'})
        code, events = self.run_it()
        self.assertEqual((code, len(self.calls)), (1, 1))
        self.assertIn('quota exceeded', events['error'][0]['text'])

    def test_the_same_words_twice(self):
        self.srt.write_text(SRT.replace('Hello Joe.', 'Aye!').replace('[Shirley]: Goodbye.', '[Joe]: Aye!'))
        self.assertEqual(self.run_it()[0], 0)
        self.assertEqual(self.mp3s(), ['001-Aye', '002-Aye', '003-Aye'])
        self.assertEqual([v for v, _ in self.calls], [mv.VOICE_IDS['Shirley'], mv.VOICE_IDS['Joe']])  # Joe's is copied
        self.calls.clear()
        self.assertEqual(self.run_it()[0], 0)
        self.assertEqual((self.calls, self.mp3s()), ([], ['001-Aye', '002-Aye', '003-Aye']))

    def test_renumbered_lines_keep_their_voices(self):
        self.run_it()
        self.calls.clear()
        body = {n: SRT.split('\n\n')[n - 1].split('\n', 1)[1] for n in (1, 2, 3)}
        self.srt.write_text(f'2\n{body[1]}\n\n3\n{body[2]}\n\n4\n{body[3]}\n')
        self.assertEqual(self.run_it()[0], 0)
        self.assertEqual((self.calls, self.mp3s()), ([], ['002-Hello_Joe', '003-Aye', '004-Goodbye']))

    def test_no_key(self):
        with mock.patch.dict(os.environ, {'ELEVENLABS_API_KEY': ''}):
            with self.assertRaises(SystemExit):
                mv.api_key(self.dir / 'none.txt')
            (self.dir / 'key.txt').write_text('from-file\n')
            self.assertEqual(mv.api_key(self.dir / 'key.txt'), 'from-file')
        self.assertEqual(mv.api_key(self.dir / 'key.txt'), 'test-key')   # The environment wins


if __name__ == '__main__':
    unittest.main()
