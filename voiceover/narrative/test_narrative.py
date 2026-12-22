"""Tests of the narrative tools that need no network: python3 -m unittest test_narrative (in this folder)."""
import datetime as dt
import json
import os
import tempfile
import unittest

import fetch_corpus
import make_narrative as mn
import weather

GUN = '2026-12-13T20:05:00Z'


def facts():
    return {
        'cameraUtcOffsetMs': 2000,
        'raceStartUtc': '2026-12-13T19:30:00Z', 'raceEndUtc': '2026-12-13T22:00:00Z',
        'ours': {'gunUtc': GUN, 'finishUtc': '2026-12-13T21:00:00Z'},
        'legs': [{'from': 'Start', 'to': 'M1', 'fromUtc': GUN, 'toUtc': '2026-12-13T20:35:00Z'},
                 {'from': 'M1', 'to': 'Finish', 'fromUtc': '2026-12-13T20:35:00Z', 'toUtc': '2026-12-13T21:00:00Z'}],
        'chapters': [{'name': 'Tack', 'type': 'tack_gybe', 'maneuver': 'tack', 'atUtc': '2026-12-13T20:15:00Z'}],
    }


def manifest():
    start = int(dt.datetime(2026, 12, 13, 20, 0, tzinfo=dt.timezone.utc).timestamp() * 1000) - 2000  # Camera clock
    return {
        'produceFolder': '/x/RACE/80-SAILVUE/20-OVERLAYS/08-TAKE08',
        'race': '/x/race.mov',
        'clips': [{'startUtcMs': start, 'durationMs': 3600 * 1000}],
        'cut': [
            {'camera': {'clip': 0, 'inMs': 0, 'outMs': 300000}},                     # 20:00 - 20:05
            {'race': {'inSec': 10, 'outSec': 40, 'marker': '> Start'}},
            {'camera': {'clip': 0, 'inMs': 300000, 'outMs': 2100000}},               # 20:05 - 20:35
            {'race': {'inSec': 40, 'outSec': 60, 'marker': '> M1'}},
            {'camera': {'clip': 0, 'inMs': 2100000, 'outMs': 3600000}},              # 20:35 - 21:00
        ],
    }


class TimelineTest(unittest.TestCase):
    def test_pieces_follow_the_cut(self):
        p = mn.timeline(manifest(), facts(), intro_sec=12)
        self.assertEqual([x['kind'] for x in p], ['intro', 'camera', 'race-animation', 'camera', 'race-animation',
                                                  'camera'])
        self.assertEqual(p[1]['start'], 12)
        self.assertEqual(p[1]['end'], 312)
        self.assertEqual(p[1]['utcFrom'], '2026-12-13T20:00:00Z')   # Camera clock + offset = instrument UTC
        self.assertEqual(p[2]['end'] - p[2]['start'], 30)
        self.assertEqual(p[2]['utcFrom'], GUN)
        self.assertIn('Start to M1', p[2]['label'])
        self.assertEqual(p[-1]['end'], 12 + 3600 + 30 + 20)

    def test_cut_with_roles(self):
        # The recap cut: live 20:00-20:35 (cut at M1's rounding 20:35-20:38), the map of it, the live rounding,
        # live to the finish chapter's end at 21:00, the final map, then after the finish
        gun_ms = int(mn.utc(GUN).timestamp() * 1000)
        m1_ms = int(mn.utc('2026-12-13T20:35:00Z').timestamp() * 1000)
        m = manifest()
        m['cut'] = [
            {'camera': {'clip': 0, 'inMs': 0, 'outMs': 2100000, 'role': 'live', 'from': 'Start', 'to': 'M1'}},
            {'race': {'inSec': 10, 'outSec': 40, 'marker': '> Start', 'role': 'leg', 'from': 'Start', 'to': 'M1',
                      'fromUtcMs': gun_ms, 'toUtcMs': m1_ms}},
            {'camera': {'clip': 0, 'inMs': 2100000, 'outMs': 2280000, 'role': 'rounding', 'from': 'M1', 'to': 'M1'}},
            {'camera': {'clip': 0, 'inMs': 2280000, 'outMs': 3600000, 'role': 'finish', 'from': 'M1', 'to': 'Finish'}},
            {'race': {'inSec': 41, 'outSec': 60, 'marker': '> M1', 'role': 'final', 'from': 'M1', 'to': 'Finish',
                      'fromUtcMs': m1_ms + 180000}},
        ]
        p = mn.timeline(m, facts(), intro_sec=0)
        self.assertEqual([x.get('role') for x in p], ['live', 'leg', 'rounding', 'finish', 'final'])
        self.assertEqual(p[1]['utcFrom'], GUN)
        self.assertEqual(p[1]['utcTo'], '2026-12-13T20:35:00Z')
        self.assertIn('Recap of Start to M1', p[1]['narration'])
        self.assertIn('standings', p[2]['narration'])
        self.assertEqual(p[4]['utcFrom'], '2026-12-13T20:38:00Z')
        self.assertEqual(p[4]['utcTo'], '2026-12-13T21:00:00Z')   # The finish, from the facts
        self.assertEqual(p[4]['end'] - p[4]['start'], 19)

    def test_events_placed_on_the_camera_footage(self):
        p = mn.timeline(manifest(), facts(), intro_sec=0)
        ev = mn.events_on_timeline(facts(), p)
        tack = next(e for e in ev if e['what'] == 'tack')
        # 20:15 is 10 min into the second camera piece, which starts at 300 + 30
        self.assertAlmostEqual(tack['seqSec'], 330 + 600, places=1)
        self.assertEqual([e['name'] for e in ev if e['what'] == 'leg end'], ['M1', 'Finish'])

    def test_race_root(self):
        self.assertEqual(str(mn.race_root(manifest())), '/x/RACE')


class CheckTest(unittest.TestCase):
    def test_sorts_stretches_and_trims(self):
        cues = [{'start_sec': 30, 'end_sec': 31, 'speaker': 'Joe', 'text': 'one two three four five six seven eight'},
                {'start_sec': 10, 'end_sec': 40, 'speaker': 'Shirley', 'text': 'hello'}]
        out, problems = mn.check(cues, first_sec=5, last_sec=100)
        self.assertEqual(out[0]['speaker'], 'Shirley')
        self.assertEqual(out[0]['end_sec'], 29.5)                    # Trimmed before the next cue
        self.assertAlmostEqual(out[1]['end_sec'], 30 + 8 / mn.WORDS_PER_SEC)   # Stretched to fit its words
        self.assertEqual(problems, [])

    def test_reports_what_cannot_fit(self):
        cues = [{'start_sec': 1, 'end_sec': 2, 'speaker': 'Pirate', 'text': ' '.join(['w'] * 20)},
                {'start_sec': 3, 'end_sec': 4, 'speaker': 'Joe', 'text': 'x'}]
        _, problems = mn.check(cues, first_sec=2, last_sec=10)
        self.assertEqual(len(problems), 3)   # Unknown speaker, in the intro, too many words for the gap

    def test_srt(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, 'a.srt')
            mn.write_srt([{'start_sec': 3661.5, 'end_sec': 3663.25, 'speaker': 'Joe', 'text': 'Ahoy'}], path)
            with open(path, encoding='utf-8') as f:
                text = f.read()
            self.assertEqual(text, '1\n01:01:01,500 --> 01:01:03,250\n[Joe]: Ahoy\n\n')
            cues = fetch_corpus.parse_srt(text)                # Reads back as the corpus reads it
            self.assertEqual(cues, [(3661.5, 3663.25, 'Joe', 'Ahoy')])


class CorpusTest(unittest.TestCase):
    def test_parse_and_names(self):
        text = '\ufeff1\r\n00:00:01,000 --> 00:00:03,500\r\n[Pirate]: Arr\r\n\r\n2\n00:00:04,000 --> 00:00:05,000\nplain\n'
        self.assertEqual(fetch_corpus.parse_srt(text), [(1.0, 3.5, 'Pirate', 'Arr'), (4.0, 5.0, None, 'plain')])
        self.assertEqual(fetch_corpus.speaker_name('Pirate'), 'Joe')
        self.assertEqual(fetch_corpus.speaker_name('shirley'), 'Shirley')
        self.assertFalse(fetch_corpus.is_human('a/b/X_adjusted.srt'))
        self.assertTrue(fetch_corpus.is_human('a/b/captions (11).srt'))
        self.assertTrue(fetch_corpus.is_human('FROM-YOTUBE/Race 1.sbv'))

    def test_race_of(self):
        self.assertEqual(fetch_corpus.race_of('2026-PACCUP-2026/90-EXPORTS/50-FIFTH-CUT.srt'), '2026-PACCUP-2026')
        self.assertEqual(fetch_corpus.race_of('2026-PACCUP-2026/60-VOICEOVER/20-SECOND-CUT/20-SECOND-CUT.srt'),
                         '2026-PACCUP-2026')
        self.assertEqual(fetch_corpus.race_of('2025-CORW/2025-SOCAL300/60-VOICEOVER/take1/a.srt'),
                         '2025-CORW/2025-SOCAL300')
        self.assertEqual(fetch_corpus.race_of('FROM-YOTUBE/dhf.sbv'), 'FROM-YOTUBE/dhf.sbv')

    def test_parse_sbv(self):
        text = '0:00:08.967,0:00:17.976\n[Shirley]: Welcome\nto the race.\n\n1:02:03.5,1:02:04.000\n[Joe]: Hello\n'
        self.assertEqual(fetch_corpus.parse_srt(text), [(8.967, 17.976, 'Shirley', 'Welcome to the race.'),
                                                        (3723.5, 3724.0, 'Joe', 'Hello')])


class WeatherTest(unittest.TestCase):
    def test_rotation_at_lov_is_none(self):
        self.assertEqual(weather.to_earth(1.0, 2.0, weather.HRRR_LOV), (1.0, 2.0))

    def test_rotation_west_of_lov(self):
        # San Francisco is 25 deg west of LoV: the grid is turned about 15.6 deg there
        u, v = weather.to_earth(0.0, 1.0, 237.5)
        self.assertAlmostEqual(abs(u), 0.269, places=2)
        self.assertAlmostEqual(v, 0.963, places=2)

    def test_default_run_is_six_hours_before(self):
        gun = weather.utc(GUN)
        self.assertEqual(weather.default_run(gun), dt.datetime(2026, 12, 13, 14, tzinfo=dt.timezone.utc))


import race_info  # noqa: E402


def info(place='2', fleet='Spinnaker 1', found=True):
    i = race_info.empty('')
    i['ourFleet'].update(name=fleet, description='Ratings < 69', boatsEntered=7)
    i['ourResult'].update(place=place, boat='Sun Dragon', correctedTime='01:27:47')
    i['fleetResults'] = [{**i['ourResult'], 'boat': 'C Cubed', 'place': '1'}, dict(i['ourResult'])]
    i['otherFleets'] = [{'name': 'Multihulls', 'boats': ['Tri Jolie'], 'winner': 'Tri Jolie'}]
    i['resultsFound'] = i['fleetFound'] = found
    return i


class RaceInfoTest(unittest.TestCase):
    def test_names_match_across_sources(self):
        self.assertEqual(race_info.norm('C  Cubed!'), race_info.norm('c cubed'))
        self.assertEqual(race_info.norm('Café &amp; Co'), 'cafenco')

    def test_html_tables_become_rows(self):
        t = race_info.html_text('<table><tr><td>1</td><td>C Cubed</td></tr><tr><td>2</td><td>Sun&nbsp;Dragon</td>'
                                '</tr></table><script>x()</script>')
        self.assertEqual(t.splitlines(), ['1 | C Cubed |', '2 | Sun\xa0Dragon |'])

    def test_documents_read_any_format_but_the_course(self):
        with tempfile.TemporaryDirectory() as d:
            for name, data in (('si.pdf', b'%PDF-1.4'), ('results.csv', b'a,b'), ('r.html', b'<p>x</p>'),
                               ('course.gpx', b'<gpx/>'), ('.DS_Store', b'')):
                with open(os.path.join(d, name), 'wb') as f:
                    f.write(data)
            blocks, skipped = race_info.documents(d)
            self.assertEqual([b['title'] for b in blocks], ['r.html', 'results.csv', 'si.pdf'])
            self.assertEqual(blocks[2]['source']['media_type'], 'application/pdf')
            self.assertEqual(skipped, ['course.gpx'])

    def test_ais_boats_by_fleet(self):
        f = {'fleet': [{'name': 'C CUBED'}, {'name': 'TRI JOLIE'}, {'name': 'SUN DRAGON', 'own': True},
                       {'name': 'ENHYDRA'}]}
        m = race_info.match_ais(info(), f)
        self.assertEqual([x.get('fleet') for x in m], ['Spinnaker 1', 'Multihulls', 'Spinnaker 1', None])

    def test_gun_local_from_longitude(self):
        f = {'ours': {'gunUtc': '2026-12-13T20:05:00Z'}, 'course': {'points': [{'lat': 37.8, 'lon': -122.45}]}}
        self.assertEqual(race_info.gun_times(f), ('20:05:00', '12:05:00', '2026-12-13'))

    def test_mentions(self):
        good = [{'text': 'Sun Dragon sailed in Spinnaker 1, seven boats.'}, {'text': 'We came second!'}]
        self.assertEqual(race_info.narration_mentions(info(), good), [])
        self.assertEqual(race_info.narration_mentions(info(), [{'text': 'In spinnaker one we were 2nd'}]), [])
        self.assertEqual(race_info.narration_mentions(info(), [{'text': 'What a day'}]),
                         ['the fleet (Spinnaker 1)', 'our place (2)'])
        # Without results only the fleet is required
        self.assertEqual(race_info.narration_mentions(info(found=False), [{'text': 'spinnaker 1'}]), [])

    def test_problems_tell_what_is_missing(self):
        self.assertEqual(race_info.problems(info()), [])
        self.assertEqual(len(race_info.problems(race_info.empty('none'))), 2)

    def test_saved_form_is_used_again(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, 'race-info.json')
            with open(path, 'w') as f:
                json.dump(info(place='3'), f)
            got, fresh = race_info.load_or_extract({}, d, path)
            self.assertFalse(fresh)
            self.assertEqual(got['ourResult']['place'], '3')

    def test_result_lines(self):
        fleet, result = mn.result_lines(info(), 'Sun Dragon')
        self.assertIn('Spinnaker 1', fleet)
        self.assertIn('place 2', result)
        _, result = mn.result_lines(info(found=False), 'Sun Dragon')
        self.assertIn('not known', result)


class EditPointTest(unittest.TestCase):
    def test_cue_stops_before_the_edit_point(self):
        cues = [{'start_sec': 10, 'end_sec': 20, 'speaker': 'Joe', 'text': 'short line'}]
        out, problems = mn.check(cues, 0, 100, edit_points=[15])
        self.assertAlmostEqual(out[0]['end_sec'], 14.8)
        self.assertEqual(problems, [])

    def test_too_long_for_its_piece_is_reported(self):
        cues = [{'start_sec': 10, 'end_sec': 20, 'speaker': 'Joe', 'text': ' '.join(['w'] * 20)}]
        _, problems = mn.check(cues, 0, 100, edit_points=[15])
        self.assertEqual(len(problems), 1)
        self.assertIn('edit point at 15 s', problems[0])

    def test_edit_points_before_the_cue_do_not_matter(self):
        cues = [{'start_sec': 10, 'end_sec': 12, 'speaker': 'Joe', 'text': 'ok'}]
        out, problems = mn.check(cues, 0, 100, edit_points=[5, 10])
        self.assertEqual((out[0]['end_sec'], problems), (12, []))


class AisMatchTest(unittest.TestCase):
    def test_names_and_finish_times(self):
        self.assertEqual(race_info.norm('Shake & Bake'), race_info.norm('SHAKE N BAKE'))
        self.assertEqual(race_info.norm("Shake 'n Bake"), race_info.norm('Shake and Bake'))
        i = info()
        i['fleetResults'][0]['finishTime'] = '13:23:24'          # C Cubed, local time
        f = {'ours': {'gunUtc': '2026-12-13T20:05:00Z'}, 'course': {'points': [{'lat': 37.8, 'lon': -122.45}]},
             'fleet': [{'name': 'C SQUARED', 'finishUtc': '2026-12-13T21:24:07Z'},
                       {'name': 'OTHER', 'finishUtc': '2026-12-13T21:40:00Z'}]}
        m = race_info.match_ais(i, f)
        self.assertEqual(m[0], {'name': 'C SQUARED', 'own': False, 'fleet': 'Spinnaker 1', 'resultsName': 'C Cubed'})
        self.assertNotIn('fleet', m[1])


if __name__ == '__main__':
    unittest.main()
