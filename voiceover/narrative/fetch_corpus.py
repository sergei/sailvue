"""Collect the past human narrations (.srt) of the channel into a style corpus.

The videos are backed up by ~/bin/aws-video-sync.sh into s3://sundragon-sailingvideos/ with the
same paths as under ~/SailingVideos, in the DEEP_ARCHIVE storage class: an object has to be restored
(Bulk: within 48 h) before it can be downloaded. Files still on this machine are copied from there.

    python3 fetch_corpus.py list        # the .srt files on S3, their storage class and restore state
    python3 fetch_corpus.py restore     # ask S3 to restore those that are neither local nor restored
    python3 fetch_corpus.py download    # copy local ones, download restored ones (run again later)
    python3 fetch_corpus.py normalize   # parse them all into corpus.jsonl

Captions downloaded from YouTube (.sbv) can be dropped anywhere under srt/, e.g. srt/FROM-YOTUBE/: normalize
reads them as well.

Needs the aws CLI with the `sailvue` profile. Corpus folder: ~/SailingVideos/NARRATIVE-CORPUS.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

BUCKET = 'sundragon-sailingvideos'
PROFILE = 'sailvue'
VIDEOS = Path.home() / 'SailingVideos'
CORPUS = VIDEOS / 'NARRATIVE-CORPUS'
RESTORE_DAYS = 7


def aws(*args):
    out = subprocess.run(['aws', *args, '--profile', PROFILE, '--output', 'json'],
                         check=True, capture_output=True, text=True).stdout
    return json.loads(out) if out.strip() else None


def is_human(key):
    """Narrations written by a person (.srt, or .sbv from YouTube): not the _adjusted copies make_voiceover.py
    writes."""
    name = key.rsplit('/', 1)[-1].lower()
    return name.endswith(('.srt', '.sbv')) and '_adjusted' not in name


def list_srt():
    """[{key, size, storage}] of every human .srt in the bucket."""
    items, token = [], None
    while True:
        args = ['s3api', 'list-objects-v2', '--bucket', BUCKET, '--max-items', '100000']
        if token:
            args += ['--starting-token', token]
        page = aws(*args) or {}
        for o in page.get('Contents', []):
            if is_human(o['Key']):
                items.append({'key': o['Key'], 'size': o['Size'], 'storage': o.get('StorageClass', 'STANDARD')})
        token = page.get('NextToken')
        if not token:
            return items


def restore_state(key):
    """'available' (not archived, or restored), 'ongoing', or 'archived'."""
    h = aws('s3api', 'head-object', '--bucket', BUCKET, '--key', key)
    if h.get('StorageClass') not in ('GLACIER', 'DEEP_ARCHIVE'):
        return 'available'
    r = h.get('Restore')
    if not r:
        return 'archived'
    return 'ongoing' if 'ongoing-request="true"' in r else 'available'


def local_path(key):
    return VIDEOS / key


def corpus_path(key):
    return CORPUS / 'srt' / key


def cmd_list(_):
    items = list_srt()
    for it in items:
        where = 'local' if local_path(it['key']).exists() else it['storage']
        print(f"{it['size']:7d}  {where:12s}  {it['key']}")
    print(f"{len(items)} files, {sum(i['size'] for i in items)} bytes, "
          f"{sum(local_path(i['key']).exists() for i in items)} on this machine")


def cmd_restore(a):
    asked = 0
    for it in list_srt():
        if local_path(it['key']).exists() or corpus_path(it['key']).exists():
            continue
        if it['storage'] not in ('GLACIER', 'DEEP_ARCHIVE'):
            continue
        state = restore_state(it['key'])
        if state != 'archived':
            print(f'{state:9s}  {it["key"]}')
            continue
        req = json.dumps({'Days': RESTORE_DAYS, 'GlacierJobParameters': {'Tier': a.tier}})
        aws('s3api', 'restore-object', '--bucket', BUCKET, '--key', it['key'], '--restore-request', req)
        print(f'requested  {it["key"]}')
        asked += 1
    print(f'{asked} restores requested ({a.tier}); run "download" again when they are done')


def cmd_download(_):
    done = waiting = 0
    for it in list_srt():
        dst = corpus_path(it['key'])
        if dst.exists():
            done += 1
            continue
        dst.parent.mkdir(parents=True, exist_ok=True)
        src = local_path(it['key'])
        if src.exists():
            shutil.copy2(src, dst)
        elif it['storage'] in ('GLACIER', 'DEEP_ARCHIVE') and restore_state(it['key']) != 'available':
            waiting += 1
            continue
        else:
            subprocess.run(['aws', 's3', 'cp', f's3://{BUCKET}/{it["key"]}', str(dst), '--profile', PROFILE,
                            '--only-show-errors'], check=True)
        done += 1
        print(f'got  {it["key"]}')
    print(f'{done} in the corpus, {waiting} still being restored')


TIME = re.compile(r'(\d+):(\d+):(\d+)[,.](\d+)\s*-->\s*(\d+):(\d+):(\d+)[,.](\d+)')
SBV_TIME = re.compile(r'^\s*(\d+):(\d+):(\d+)\.(\d+),(\d+):(\d+):(\d+)\.(\d+)\s*$')   # YouTube: 0:00:08.967,0:00:17.976
SPEAKER = re.compile(r'^\s*\[([^\]]+)\]\s*:\s*')


def parse_srt(text):
    """[(start_s, end_s, speaker or None, text)] of an .srt or .sbv; speaker from a leading "[Name]:"."""
    cues = []
    for block in re.split(r'\n\s*\n', text.replace('\r\n', '\n').replace('\ufeff', '')):
        lines = [l for l in block.strip().split('\n') if l.strip()]
        for i, line in enumerate(lines):
            m = TIME.search(line) or SBV_TIME.match(line)
            if not m:
                continue
            g = m.groups()
            start = int(g[0]) * 3600 + int(g[1]) * 60 + int(g[2]) + float('0.' + g[3])
            end = int(g[4]) * 3600 + int(g[5]) * 60 + int(g[6]) + float('0.' + g[7])
            body = ' '.join(lines[i + 1:]).strip()
            sm = SPEAKER.match(body)
            speaker = sm.group(1).strip() if sm else None
            body = SPEAKER.sub('', body).strip()
            if body:
                cues.append((start, end, speaker, body))
            break
    return cues


def speaker_name(s):
    """Joe / Shirley / other, as make_voiceover.py names them (Pirate = Joe)."""
    if not s:
        return None
    return 'Joe' if s.lower() in ('joe', 'pirate', 'pirate joe') else s.strip().title()


def race_of(rel):
    """The race a narration belongs to: its path up to 60-VOICEOVER or 90-EXPORTS (2026-PACCUP-2026,
    2025-CORW/2025-SOCAL300), or the file itself when it has neither (a video's captions from YouTube)."""
    parts = rel.split('/')
    for i, part in enumerate(parts[:-1]):
        if part in ('60-VOICEOVER', '90-EXPORTS'):
            return '/'.join(parts[:i]) or rel
    return rel


def cmd_normalize(_):
    seen, files, rows = {}, [], []
    for p in sorted((CORPUS / 'srt').rglob('*')):
        if not p.is_file() or not is_human(p.name):
            continue
        raw = p.read_bytes()
        digest = hashlib.sha1(raw).hexdigest()
        rel = p.relative_to(CORPUS / 'srt').as_posix()
        if digest in seen:
            print(f'duplicate  {rel} = {seen[digest]}')
            continue
        seen[digest] = rel
        cues = parse_srt(raw.decode('utf-8', errors='replace'))
        speakers = sorted({speaker_name(c[2]) for c in cues if c[2]})
        both = 'Joe' in speakers and 'Shirley' in speakers
        files.append({'file': rel, 'project': rel.split('/')[0], 'race': race_of(rel), 'cues': len(cues),
                      'speakers': speakers, 'dialogue': both,
                      'duration_s': round(max((c[1] for c in cues), default=0), 1), 'mtime': p.stat().st_mtime})
        for start, end, spk, body in cues:
            rows.append({'file': rel, 'start': round(start, 3), 'end': round(end, 3),
                         'speaker': speaker_name(spk), 'text': body})
    # Each race's cuts are versions of one narration: only the newest with Joe and Shirley is a style example
    newest = {}
    for x in files:
        if x['dialogue'] and x['mtime'] > newest.get(x['race'], -1):
            newest[x['race']] = x['mtime']
    for x in files:
        x['latest'] = x['dialogue'] and x['mtime'] == newest[x['race']]
        x['mtime'] = round(x['mtime'])
    with open(CORPUS / 'corpus.jsonl', 'w') as f:
        for r in rows:
            f.write(json.dumps(r, ensure_ascii=False) + '\n')
    with open(CORPUS / 'files.json', 'w') as f:
        json.dump(files, f, indent=1, ensure_ascii=False)
    dialogue = [x for x in files if x['dialogue']]
    latest = [x for x in dialogue if x['latest']]
    print(f'{len(files)} narrations, {len(rows)} cues; {len(dialogue)} with both Joe and Shirley, '
          f'{len(latest)} of them the latest of their race (the style examples):')
    for x in dialogue:
        print(f"  {x['cues']:4d} cues  {'*' if x['latest'] else ' '} {x['file']}")


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('list').set_defaults(fn=cmd_list)
    r = sub.add_parser('restore')
    r.add_argument('--tier', default='Bulk', choices=['Bulk', 'Standard'],
                   help='Bulk: within 48 h, cheapest; Standard: within 12 h')
    r.set_defaults(fn=cmd_restore)
    sub.add_parser('download').set_defaults(fn=cmd_download)
    sub.add_parser('normalize').set_defaults(fn=cmd_normalize)
    a = ap.parse_args(argv)
    a.fn(a)


if __name__ == '__main__':
    main(sys.argv[1:])
