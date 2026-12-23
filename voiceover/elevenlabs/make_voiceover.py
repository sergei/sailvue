"""Make the MP3s of a narration with ElevenLabs, one per subtitle of an .srt, and <name>_adjusted.srt timed to them.

    python3 make_voiceover.py --srt-name FILE.srt --output-dir DIR      (or @args/some.txt)

A line of "[+Joe]: ..." is joined to the one before: it starts as that one ends, with the silence between them trimmed.

A line whose text already has an MP3 in the folder reuses it, so only new and edited lines are paid for. The API key
is taken from ELEVENLABS_API_KEY, else from elevenlabs-key.txt beside this script.
"""
import argparse
import hashlib
import json
import math
import re
import os
import shutil
import subprocess
import sys
from datetime import datetime, timedelta
from pathlib import Path

import requests
from mutagen import MutagenError
from mutagen.id3 import ID3, TXXX, ID3NoHeaderError
from mutagen.mp3 import MP3

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import script_progress  # noqa: E402

KEY_FILE = HERE / 'elevenlabs-key.txt'

TIMEOUT_SEC = 120

VOICE_IDS = {
    'Paul': 'WLKp2jV6nrS8aMkPPDRO',
    'Alexander': 'bWD9lIQeeSXBIWPT0mu4',
    'Jacob': 'KHx6YfZBu23HH6GJtSrW',
    'CS': 'tWGXkYJGea4wMBN4mLD1',
    'Pirate': 'PPzYpIqttlTYA83688JI',
    'Joe': 'PPzYpIqttlTYA83688JI',
    'Shirley': 'L4so9SudEsIYzE9j4qlR',
}

# Position of each speaker in the stereo field, -1 is full left, 1 is full right. Unlisted speakers are centered
SPEAKER_PAN = {
    'Shirley': -0.3,
    'Joe': 0.3,
}


class LineError(Exception):
    """This line has no voice; the others may still get theirs."""


class ServiceError(Exception):
    """ElevenLabs refuses the key or the account is out of credits: every other line would fail too."""


def api_key(key_file=KEY_FILE):
    key = os.environ.get('ELEVENLABS_API_KEY', '').strip()
    if not key and key_file.exists():
        key = key_file.read_text().strip()
    if not key:
        sys.exit(f'No ElevenLabs API key: set it in sailvue (Tools > Options > Narration), in ELEVENLABS_API_KEY '
                 f'or in {key_file}')
    return key


def get_voice_id(require_voice_name, text, default_voice_id):
    """(text without the speaker's name, voice id, speaker or None) of a subtitle such as "[Joe]: Ahoy" or "[+Joe]: Ahoy"."""
    match = re.search(r'\[(.*?)]:', text)
    if not match:
        if require_voice_name:
            raise LineError('no speaker, such as [Joe]:, in the text')
        return text, default_voice_id, None
    speaker = match.group(1).lstrip('+').strip()
    if speaker not in VOICE_IDS:
        print(f'Unknown speaker: {speaker}')
        if require_voice_name:
            raise LineError(f'unknown speaker {speaker}')
    # Remove speaker name from the text along with the leading and training spaces
    text = re.sub(r'\[(.*?)\]:', '', text).strip()
    return text, VOICE_IDS.get(speaker, default_voice_id), speaker


def name_parts(file_name):
    """(number, words, text hash) of an MP3 made here, 012-Down_comes_the_kite-<hash>.mp3, or None."""
    match = re.fullmatch(r'(\d+)-(\w*)-([0-9a-f]{32})\.mp3', os.path.basename(file_name), re.IGNORECASE)
    return (int(match.group(1)), match.group(2), match.group(3)) if match else None


def error_text(response):
    """The message in an ElevenLabs error response, else its text."""
    try:
        detail = response.json().get('detail')
        return detail.get('message') or str(detail) if isinstance(detail, dict) else str(detail)
    except (ValueError, AttributeError):
        return response.text[:200]


def make_voiceover_file(number, text, key, voice_id, output_dir, speaker=None, used=None):
    """The MP3 of a line: the one already in the folder for the same text, else a new one from ElevenLabs.
    used: {file: speaker} of the lines before this one. A file is one line's: when a line is said twice, the
    second gets a copy, or its own voice if somebody else says it."""
    used = {} if used is None else used
    # Make text hash to check if we already have the voiceover
    text_hash = hashlib.md5(text.encode()).hexdigest()
    # Construct file name from first few words and a hash
    # Remove any special characters from the file name
    words = re.sub(r'\W+', '', '_'.join(text.split()[:4]))
    file_name = os.path.join(output_dir, f'{number:03d}-{words}-{text_hash}.mp3')

    same_text = [os.path.join(output_dir, f) for f in sorted(os.listdir(output_dir))
                 if name_parts(f) and name_parts(f)[2] == text_hash]
    free = [f for f in same_text if f not in used]
    if free:
        found = next((f for f in free if name_parts(f)[0] == number), free[0])
        print(f'File {found} for this text already exists, skipping ...')
        used[found] = speaker
        return found
    said = next((f for f in same_text if used[f] == speaker), None)
    if said:
        shutil.copyfile(said, file_name)
        used[file_name] = speaker
        return file_name

    # Make the voiceover using eleven labs API
    url = f"https://api.elevenlabs.io/v1/text-to-speech/{voice_id}"
    headers = {
        "Accept": "audio/mpeg",
        "Content-Type": "application/json",
        "xi-api-key": key
    }

    data = {
        "text": text,
        "model_id": "eleven_multilingual_v2",
        "voice_settings": {
            "stability": 0.6,
            "similarity_boost": 0.6,
            "style": 0.5,
            "use_speaker_boost": True,
        }
    }

    print(f'Creating file {file_name} ...')
    try:
        response = requests.post(url, json=data, headers=headers, timeout=TIMEOUT_SEC)
    except requests.RequestException as e:
        raise LineError(f'ElevenLabs not reached: {type(e).__name__}') from e
    if response.status_code in (401, 402, 403):
        raise ServiceError(f'ElevenLabs refused ({response.status_code}): {error_text(response)}')
    if response.status_code != 200:
        raise LineError(f'ElevenLabs error {response.status_code}: {error_text(response)}')

    # Never leave half a file under the final name: it would be taken for this line's voice next time
    with open(file_name + '.part', 'wb') as f:
        f.write(response.content)
    os.replace(file_name + '.part', file_name)

    print(f'File name: {file_name} created')
    used[file_name] = speaker
    return file_name


LOUDNORM_TAG = 'loudnorm'
TRIM_TAG = 'trimmed'       # 'start', 'end' or 'start end': where the silence is already gone
SILENCE_DB = -45
JOIN_PAUSE_SEC = 0.1       # Silence left on each side of a join, so that no word is clipped
FAR_JOIN_SEC = 10          # A join that moves a line by more may take it off its footage
TRUE_PEAK = -1.5
LOUDNESS_RANGE = 11


def processing_tag(target_lufs, pan):
    return f'{target_lufs} pan={pan}'


def read_tag(file_name, desc):
    try:
        frame = ID3(file_name).get(f'TXXX:{desc}')
    except ID3NoHeaderError:
        return ''
    return frame.text[0] if frame is not None and frame.text else ''


def is_processed(file_name, target_lufs, pan):
    return read_tag(file_name, LOUDNORM_TAG) == processing_tag(target_lufs, pan)


def edge_silence(log):
    """(where the sound starts, where it ends or None for the end of the file) from ffmpeg's silencedetect"""
    events = [(kind, float(sec)) for kind, sec in re.findall(r'silence_(start|end): (-?[\d.]+)', log)]
    duration = re.search(r'Duration: (\d+):(\d+):([\d.]+)', log)
    duration = int(duration[1]) * 3600 + int(duration[2]) * 60 + float(duration[3]) if duration else None
    start, end = 0.0, None
    if len(events) > 1 and events[0][0] == 'start' and events[0][1] < 0.02:
        start = events[1][1]
    # Some versions of ffmpeg end the last silence with the file, others leave it open
    if events and events[-1][0] == 'start':
        end = events[-1][1]
    elif len(events) > 1 and duration is not None and events[-1][1] > duration - 0.06:
        end = events[-2][1]
    if end is not None and end <= start:   # All silent
        return 0.0, None
    return start, end


def trim_filter(file_name, edges):
    """The ffmpeg filter that cuts the silence at these edges ('start', 'end'), but for a short pause; '' if none"""
    result = subprocess.run(['ffmpeg', '-hide_banner', '-nostats', '-i', file_name,
                             '-af', f'silencedetect=n={SILENCE_DB}dB:d=0.03', '-f', 'null', '-'],
                            check=True, capture_output=True, text=True)
    start, end = edge_silence(result.stderr)
    parts = []
    if 'start' in edges and start > JOIN_PAUSE_SEC:
        parts.append(f'start={start - JOIN_PAUSE_SEC:.3f}')
    if 'end' in edges and end is not None:
        parts.append(f'end={end + JOIN_PAUSE_SEC:.3f}')
    return f'atrim={":".join(parts)},asetpts=PTS-STARTPTS' if parts else ''


def process_audio(file_name, loudness, edges):
    """Trims the silence at these edges ('start', 'end') and, with loudness = (target LUFS, pan), pans the voice in the
    stereo field and applies two pass EBU R128 loudness normalization, so all voiceovers have the same perceived
    volume. All in one encoding.
    """
    filters = []
    if edges:
        print(f'Trimming the silence of {file_name}, {" and ".join(sorted(edges))} ...')
        trim = trim_filter(file_name, edges)
        if trim:
            filters.append(trim)
    if loudness:
        target_lufs, pan = loudness
        print(f'Normalizing {file_name} to {target_lufs} LUFS, pan {pan} ...')
        # Constant power pan, so the loudness doesn't depend on the position.
        # Downmix to mono first, so already processed stereo files can be re-panned
        theta = (pan + 1) * math.pi / 4
        filters.append('aformat=channel_layouts=mono,'
                       f'pan=stereo|c0={math.cos(theta):.4f}*c0|c1={math.sin(theta):.4f}*c0')
        loudnorm = f'loudnorm=I={target_lufs}:TP={TRUE_PEAK}:LRA={LOUDNESS_RANGE}'

        # First pass: measure the loudness
        result = subprocess.run(['ffmpeg', '-hide_banner', '-nostats', '-i', file_name,
                                 '-af', ','.join(filters + [loudnorm + ':print_format=json']), '-f', 'null', '-'],
                                check=True, capture_output=True, text=True)
        stats = json.loads(result.stderr[result.stderr.rindex('{'):result.stderr.rindex('}') + 1])

        # Second pass: apply a constant gain based on the measurements
        filters.append(f"{loudnorm}:measured_I={stats['input_i']}:measured_TP={stats['input_tp']}"
                       f":measured_LRA={stats['input_lra']}:measured_thresh={stats['input_thresh']}"
                       f":offset={stats['target_offset']}:linear=true")

    done = {LOUDNORM_TAG: processing_tag(*loudness) if loudness else read_tag(file_name, LOUDNORM_TAG),
            TRIM_TAG: ' '.join(sorted(edges | set(read_tag(file_name, TRIM_TAG).split()), reverse=True))}
    # Mark the file as processed, so we don't re-encode it on every run. Before it gets its name: a file trimmed but
    # not marked would be trimmed again
    target = file_name
    if filters:
        target = file_name + '.tmp.mp3'
        subprocess.run(['ffmpeg', '-hide_banner', '-nostats', '-y', '-i', file_name, '-af', ','.join(filters),
                        '-ar', '44100', '-ac', '2', '-c:a', 'libmp3lame', '-b:a', '192k', target],
                       check=True, capture_output=True, text=True)
    try:
        tags = ID3(target)
    except ID3NoHeaderError:
        tags = ID3()
    for desc, value in done.items():
        if value:
            tags.add(TXXX(encoding=3, desc=desc, text=[value]))
    tags.save(target)
    if target != file_name:
        os.replace(target, file_name)


def get_speaker_pans(param):
    pans = dict(SPEAKER_PAN)
    for item in param.pan or []:
        name, value = item.split('=')
        pans[name.strip()] = float(value)
    return pans


def process_if_needed(param, file_name, speaker, edges=frozenset()):
    """edges: 'start' if the line is joined to the one before, 'end' if the next one is joined to it"""
    pan = get_speaker_pans(param).get(speaker, 0.0)
    loudness = None if param.no_normalize or is_processed(file_name, param.target_lufs, pan) else (param.target_lufs, pan)
    edges = set(edges) - set(read_tag(file_name, TRIM_TAG).split()) if edges else set()
    if loudness or edges:
        process_audio(file_name, loudness, edges)


def decode_time(line):
    """ Decodes SRT time stamp such as 00:03:20,476 --> 00:03:22,671
    """
    idx = line.find('-->')
    s = line[0:idx].strip()
    time_from = datetime.strptime(s, "%H:%M:%S,%f")
    s = line[idx+3:].strip()
    time_to = datetime.strptime(s, "%H:%M:%S,%f")
    return time_from, time_to


def encode_time(t):
    """ Encodes SRT time stamp such as 00:03:20,476
    """
    return f"{t.strftime('%H:%M:%S')},{t.microsecond // 1000:03d}"


def make_chapter(number, start_time, end_time, text, file_name, speaker, joined=False):
    audio = MP3(file_name)
    # Round up to whole milliseconds, so the subtitle is never shorter than the audio
    mp3_duration_sec = timedelta(milliseconds=math.ceil(audio.info.length * 1000))
    text_hash = name_parts(file_name)[2]
    return {
        'number': number,
        'start_time': start_time,
        'end_time': end_time,
        'text': text,
        'mp3_duration_sec': mp3_duration_sec,
        'hash': text_hash,
        'file_name': file_name,
        'speaker': speaker,
        'joined': joined
    }


def adjust_time_stamps(chapters):
    """Makes each line as long as its MP3, and start after the one before ends: right as it ends if it is joined to it.
    Returns [(number, seconds)] of the lines that a join moved far, later if above 0."""
    far = []
    for i, chapter in enumerate(chapters):
        written = chapter['start_time']
        if i > 0 and (chapter['joined'] or written < chapters[i - 1]['end_time']):
            chapter['start_time'] = chapters[i - 1]['end_time']
        chapter['end_time'] = chapter['start_time'] + chapter['mp3_duration_sec']
        moved = (chapter['start_time'] - written).total_seconds()
        if chapter['joined'] and abs(moved) > FAR_JOIN_SEC:
            far.append((chapter['number'], moved))
    return far


def read_srt(srt_name):
    """[(number, start, end, text)]. The text ends with a new line, as the hashes of the MP3s made so far."""
    cues = []
    with open(srt_name, 'rt', encoding="utf-8-sig") as srt_file:
        blocks = re.split(r'\n[ \t]*(?:\n[ \t]*)+', srt_file.read().strip())
    for block in blocks:
        lines = [line.strip() for line in block.split('\n')]
        if lines == ['']:
            continue
        try:
            number = int(lines[0])
            start_time, end_time = decode_time(lines[1])
        except (ValueError, IndexError):
            sys.exit(f'{srt_name}: not a subtitle: {" / ".join(lines[:2])}')
        if len(lines) > 2:
            cues.append((number, start_time, end_time, '\n'.join(lines[2:]) + '\n'))
    return cues


def rename_to_numbers(chapters, output_dir):
    """Makes the number in each file name the number of its chapter, which is how the panel finds the file."""
    moves = []
    for chapter in chapters:
        number, words, text_hash = name_parts(chapter['file_name'])
        if number != chapter['number']:
            desired = os.path.join(output_dir, f"{chapter['number']:03d}-{words}-{text_hash}.mp3")
            print(f"Renaming {chapter['file_name']} to {desired}")
            moves.append((chapter['file_name'] + '.moving', desired))
            os.rename(chapter['file_name'], chapter['file_name'] + '.moving')   # The name may be another's until all moved
            chapter['file_name'] = desired
    for temporary, desired in moves:
        os.replace(temporary, desired)


def make_voiceover(param):
    progress = script_progress.Progress(param.progress_json)
    output_dir = os.path.abspath(os.path.expanduser(param.output_dir))
    srt_name = os.path.expanduser(param.srt_name)
    default_voice_id = VOICE_IDS['Paul']
    key = api_key()
    cues = read_srt(srt_name)
    if len({c[0] for c in cues}) != len(cues):
        sys.exit(f'{srt_name}: two subtitles have the same number')
    if not cues:
        sys.exit(f'{srt_name}: no subtitles')
    os.makedirs(output_dir, exist_ok=True)

    # Which lines follow straight on from the one before. The tag is no part of the text, so it costs no new voice
    joins = [bool(re.match(r'\[\+', text)) for _, _, _, text in cues]
    if joins[0]:
        joins[0] = False
        progress.warning(f'line {cues[0][0]}: joined, but there is no line before it')

    chapters, failed, used = [], [], {}
    before = set(os.listdir(output_dir))
    for i, (number, start_time, end_time, text) in enumerate(cues):
        progress.step(f'Line {i + 1} of {len(cues)}: {" ".join(text.split())}', 100 * i / len(cues))
        try:
            text, voice_id, speaker = get_voice_id(param.require_voice_name, text, default_voice_id)
            file_name = make_voiceover_file(number, text, key, voice_id, output_dir, speaker, used)
            edges = {edge for edge, joined in (('start', joins[i]), ('end', i + 1 < len(cues) and joins[i + 1])) if joined}
            process_if_needed(param, file_name, speaker, edges)
            chapters.append(make_chapter(number, start_time, end_time, text, file_name, speaker, joins[i]))
        except ServiceError as e:
            sys.exit(f'{e}. Stopped at line {number}; the lines made so far are kept')
        except LineError as e:
            failed.append(number)
            progress.warning(f'line {number}: {e}')
        except (subprocess.CalledProcessError, OSError, MutagenError) as e:
            failed.append(number)
            detail = (e.stderr or '').strip().split('\n')[-1] if isinstance(e, subprocess.CalledProcessError) else e
            progress.warning(f'line {number}: its audio was not processed: {detail}')
    if failed:
        # An adjusted .srt without them would look finished
        sys.exit(f'{len(failed)} of {len(cues)} lines have no voice ({", ".join(map(str, failed))}). '
                 f'Run it again: the lines made so far are kept')

    for number, moved in adjust_time_stamps(chapters):
        progress.warning(f'line {number}: joined, so it starts {abs(moved):.0f} s {"later" if moved > 0 else "earlier"} '
                         f'than written; check that it is still on its footage')

    # Make new .SRT file with adjusted time stamps
    # Create new .SRT file name
    srt_output_name = os.path.splitext(srt_name)[0] + '_adjusted.srt'
    with open(srt_output_name, 'wt', encoding="utf-8") as srt_output_file:
        for chapter in chapters:
            srt_output_file.write(f"{chapter['number']}\n")
            srt_output_file.write(
                f"{encode_time(chapter['start_time'])} --> {encode_time(chapter['end_time'])}\n")
            if chapter['speaker'] is not None:
                srt_output_file.write(f"[{'+' if chapter['joined'] else ''}{chapter['speaker']}]: ")
            srt_output_file.write(f"{chapter['text']}\n\n")

    # Make sure that chapter number in file name matches actual chapter number
    rename_to_numbers(chapters, output_dir)

    # Move orphan MP3 files to the separate directory
    proper_files = {os.path.basename(chapter['file_name']) for chapter in chapters}
    for file in os.listdir(output_dir):
        if name_parts(file) and file not in proper_files:
            orphans_dir = os.path.join(output_dir, 'orphans')
            print(f'Moving orphan file {file} to {orphans_dir}')
            os.makedirs(orphans_dir, exist_ok=True)
            os.replace(os.path.join(output_dir, file), os.path.join(orphans_dir, file))

    made = len({c['hash'] for c in chapters} - {name_parts(f)[2] for f in before if name_parts(f)})
    progress.step(f'{srt_output_name} created: {len(chapters)} lines, {made} of them new', 100)
    progress.result(adjustedSrt=srt_output_name, outputDir=output_dir, lines=len(chapters), newLines=made)


def main(argv):
    parser = argparse.ArgumentParser(fromfile_prefix_chars='@')  # Allow arguments to be read from file
    parser.add_argument("--srt-name", help="Name of .SRT file", required=True)
    parser.add_argument("--output-dir", help="Output directory", required=True)
    parser.add_argument("--require-voice-name", help="Require voice name in the text", action='store_true')
    parser.add_argument("--target-lufs", help="Target loudness of the voiceover files", type=float, default=-16.0)
    parser.add_argument("--no-normalize", help="Don't normalize loudness of the voiceover files", action='store_true')
    parser.add_argument("--pan", help="Speaker position in stereo field as NAME=VALUE, -1 is left, 1 is right",
                        action='append')
    script_progress.add_argument(parser)
    make_voiceover(parser.parse_args(argv))


if __name__ == '__main__':
    script_progress.run(main, sys.argv[1:])
