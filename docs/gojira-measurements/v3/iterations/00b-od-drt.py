#!/usr/bin/env python3
# DEPRECATED (24-legacy-remove, R96): historical script referencing removed driveLayout/driveSel parameters.
"""Run from the repo root: python3 .../00b-od-drt.py BASE CANDIDATE NEW_RUN_DIR."""
import array
import math
from pathlib import Path
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET

FIXTURES = Path(__file__).resolve().parent
ARCHIVE = Path('docs/archive/v2')
PARAMS = FIXTURES / '00b-od-drt-direct.json'
LEGACY = FIXTURES / '00b-od-drt-v4.xml'
DI = ARCHIVE / 'ab-verification/work/in/DI_A01.wav'
S1 = ARCHIVE / 'inputs/synthetic/S1.wav'
S2 = ARCHIVE / 'inputs/synthetic/S2_-36.wav'


# Parameter registry contract (04-sub-c-tails, replaces the old hard-coded "130").
# The 130 IDs of 00a-params.tsv must stay, in the same relative order and with the same type/range/default
# (eqMode may only extend its range: Neve 1073, commit 9dfec69). Everything else must be a known later addition:
#   neve*      8 IDs, inserted in the middle of the list at 9dfec69 (before this contract; relative order of the old IDs
#              is unchanged; hosts address parameters by hashed ID because versionHint >= 1);
#   kg*        8 IDs (08-key-host) appended;
#   grind*     5 IDs, inserted mid-list like neve*;
#   chugAdv_*  8 IDs (04-sub-c) appended after kg*;
#   LATER_IDS  appended by stages 05-14, in this order (list taken from 91cba53 on 22.12.2026). Append new IDs here.
OLD_IDS = [line.split('\t')[0] for line in (FIXTURES / '00a-params.tsv').read_text().splitlines()[1:]]
NEVE_IDS = ['neveHpf', 'neveLfFreq', 'neveLfGain', 'neveMidFreq', 'neveMidGain', 'neveHfGain', 'neveInput', 'neveOut']
KG_IDS = ['kgOn', 'kgThresh', 'kgRelease', 'kgHold', 'kgRange', 'kgHpf', 'kgDetector', 'kgBypass']
CHUGADV_IDS = ['chugAdv_chug', 'chugAdv_low_cut', 'chugAdv_focus_freq', 'chugAdv_out_trim', 'chugAdv_mode',
               'chugAdv_bypass', 'chugAdv_sub_mix', 'chugAdv_engine']
GRIND_IDS = ['grindOn', 'grindMode', 'grindBoost', 'grindSat', 'grindTrim']
LATER_IDS = [
    'kgMode', 'driveLayout', 'driveSel', 'fuzzOn', 'fuzzMode', 'fuzzAmount',
    'fuzzBass', 'fuzzTreble', 'fuzzLevel', 'pedalNamOn', 'pedalNamIn', 'pedalNamOut',
    'dlyDuck', 'doublerLayout', 'revMode', 'revDuck', 'shimmerOn', 'shimmerPitch',
    'shimmerDecay', 'shimmerDamping', 'shimmerDuck', 'shimmerMix', 'shimmerFreeze',
    'tremOn', 'tremMode', 'tremShape', 'tremSync', 'tremRate', 'tremNote', 'tremDepth', 'tremPhase',
    'rdlOn', 'rdlTime', 'rdlSync', 'rdlNote', 'rdlFb', 'rdlMix', 'rdlLowCut', 'rdlHighCut',
    'compOn', 'compMode', 'compThresh', 'compRatio', 'compAttack', 'compRelease', 'compMix', 'compMakeup',
    'tgOn', 'tgSteps', 'tgRate', 'tgAttack', 'tgRelease', 'tgSwing', 'tgMix', 'tgTrigger', 'tgThresh',
    *[f'tgStep{i:02d}' for i in range(1, 33)],
    'secPreFxOn', 'secPitchOn', 'secDriveOn', 'secModOn', 'limOn', 'limCeiling', 'preEqOn',
    *[f'preEq{i}{k}' for i in range(1, 4) for k in ('Freq', 'Q', 'Gain')],
    'hm2On', 'hm2Drive', 'hm2Bass', 'hm2Treble', 'hm2Level', 'subLevel', 'eqPosition',
    *['radio_' + k for k in ('low_cut', 'high_cut', 'drive', 'mode', 'mono', 'noise', 'mix', 'bypass')],
    *['glitch_' + k for k in ('mode', 'rate', 'grain_len', 'pitch_drop', 'chaos', 'filter', 'mix', 'sync_daw', 'bypass',
                              'free_bpm', 'smooth', 'seed')],
    'cabDynamics',  # 11-cab-dynamics
    'cabAMute', 'cabASolo', 'cabBMute', 'cabBSolo',  # 11-mir-dsp
    *[f'cab{c}{k}' for c in 'CDEF' for k in ('On', 'Level', 'Pan', 'Delay', 'Phase', 'Hpf', 'Lpf', 'Mute', 'Solo')],
]
REGISTRY = {'counts': {}, 'count': None}


def registry_check(exe):
    """Verify the parameter registry of a renderer binary against the contract above; return the number of IDs."""
    key = str(exe)
    if key in REGISTRY['counts']:
        return REGISTRY['counts'][key]
    text = subprocess.run([key, '--print-params'], capture_output=True, text=True, check=True).stdout
    rows = [line.split('\t') for line in text.splitlines()[1:] if line]
    ids = [r[0] for r in rows]
    cur = dict(zip(ids, rows))
    old_rows = {line.split('\t')[0]: line.split('\t')
                for line in (FIXTURES / '00a-params.tsv').read_text().splitlines()[1:]}
    if len(set(ids)) != len(ids):
        raise AssertionError('duplicate parameter IDs')
    if [i for i in ids if i in set(OLD_IDS)] != OLD_IDS:
        raise AssertionError('the 130 previous IDs are missing or reordered')
    for i in OLD_IDS:
        a, b = old_rows[i], cur[i]
        # 24-names renamed parameters and choices: the texts are free, the number of choices is not (buzzrig_old_names_test).
        a, b = ([r[0], '', *r[2:9], '; '.join(c.split('=')[0] for c in r[9].split('; ')) if r[9] else ''] for r in (a, b))
        if i == 'eqMode':
            if a[:4] != b[:4] or float(b[4]) < float(a[4]) or a[5:9] != b[5:9] or not b[9].startswith(a[9]):
                raise AssertionError('eqMode changed incompatibly')
        elif i in ('cabADelay', 'cabBDelay'):  # R23: the step went from 0.05 to 0.01 ms, the old values are on the new grid
            if a[:5] + a[6:] != b[:5] + b[6:] or (a[5], b[5]) not in (('0.05', '0.05'), ('0.05', '0.01')):
                raise AssertionError('cab delay changed incompatibly')
        elif a != b:
            raise AssertionError(('previous parameter changed', a, b))
    extra = [i for i in ids if i not in set(OLD_IDS)]
    allowed = set(NEVE_IDS + GRIND_IDS + KG_IDS + CHUGADV_IDS + LATER_IDS)
    if set(extra) - allowed:
        raise AssertionError(('unknown new parameters, extend the contract', sorted(set(extra) - allowed)))
    appended = [i for i in extra if i not in NEVE_IDS + GRIND_IDS]
    if ids[len(ids) - len(appended):] != appended or any(i in appended for i in ids[:ids.index(OLD_IDS[-1]) + 1]):
        raise AssertionError('later IDs are not appended after the previous IDs')
    if appended != [i for i in KG_IDS + CHUGADV_IDS + LATER_IDS if i in appended]:
        raise AssertionError('appended IDs are out of order')
    REGISTRY['counts'][key] = len(ids)
    REGISTRY['count'] = len(ids)
    print('registry', Path(key).name, len(ids), 'IDs: 130 previous unchanged and in order;',
          sum(i in NEVE_IDS + GRIND_IDS for i in extra), 'neve*/grind* inserted mid-list;', len(appended), 'appended at the end', flush=True)
    return len(ids)


# Sessions saved before 07-drt-filter / 07-od-tone carry no law markers and restore with the pre-07 DRT filter and OD Tone
# laws (by design, "old sessions bit-identical"). The "direct" side of these scenarios is a fresh instance with the current
# laws, so the equivalence "restore == direct" only holds for a fixture that carries the current markers
# (BuzzRigProcessor.cpp: drtFilterLaw="rc", odToneLaw="bank", odClipLaw="feedback"). The archived fixtures stay untouched; markers are added to a copy.
LAW_MARKERS = ' drtFilterLaw="rc" odToneLaw="bank" odClipLaw="feedback"'


def law_marked_bytes(xml):
    """Add the current-law markers to the root element of a v4 state (bytes or str)."""
    is_bytes = isinstance(xml, bytes)
    text = xml.decode() if is_bytes else xml
    if 'odToneLaw=' not in text:
        text = text.replace('<BUZZRIG_STATE', '<BUZZRIG_STATE' + LAW_MARKERS, 1)
    return text.encode() if is_bytes else text


def old_only(state):
    """Restrict a raw/effective state dict to the 130 previous IDs (for comparisons across binaries)."""
    return {k: v for k, v in state.items() if k.removeprefix('raw:') in set(OLD_IDS)}


def render(exe, work, name, source, block, options):
    # Warm-up: before 11-ir-start the first samples of a cold render were not repeatable, so such a base cannot be compared cold.
    cmd = [str(exe), '--in', str(source), '--out', str(work / (name + '.wav')),
           '--block', str(block), '--warmup-sec', '1', '--print-state',
           '--print-latency', '--alloc-check', '--sr-check', '--state-check', *options]
    with (work / (name + '.log')).open('w') as log:
        subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, check=True)
    lines = (work / (name + '.log')).read_text().splitlines()
    if any('state_check: FAIL' in line for line in lines):
        raise AssertionError('state-check failed: ' + name)
    values = dict(line.split('\t', 1) for line in lines if line.count('\t') == 1)
    for key, expected in {'latency_samples': '58', 'state_check_params': str(registry_check(exe)),
                          'state_check_param_mismatch': '0', 'state_check_slot_mismatch': '0',
                          'state_check_latency_after_prepare': '58', 'alloc_check_probe_active': '1',
                          'alloc_check_new_calls': '0'}.items():
        if values.get(key) != expected:
            raise AssertionError((name, key, values.get(key), expected))
    ids = [line.split('\t')[0] for line in (FIXTURES / '00a-params.tsv').read_text().splitlines()[1:]]
    return {key: float(values[key]) for key in ids}


def samples(path):
    with path.open('rb') as f:
        if f.read(12)[8:] != b'WAVE':
            raise ValueError(path)
        while header := f.read(8):
            tag, size = struct.unpack('<4sI', header)
            if tag == b'data':
                values = array.array('f', f.read(size))
                if sys.byteorder != 'little':
                    values.byteswap()
                return values
            f.seek(size + size % 2, 1)
    raise ValueError(path)


def difference(a, b):
    if len(a) != len(b):
        raise AssertionError('different lengths')
    peaks = [0.0, 0.0]
    for i, (x, y) in enumerate(zip(a, b)):
        if not (math.isfinite(x) and math.isfinite(y)):
            raise AssertionError('nonfinite sample')
        peaks[i % 2] = max(peaks[i % 2], abs(x - y))
    return peaks


def xml_state(path):
    root = ET.parse(path).getroot()
    if root.attrib['t3kStateVersion'] != '7':
        raise AssertionError('wrong state version')
    params = {e.attrib['id']: e.get('value') for e in root.findall('PARAM')}
    if len(params) != len(root.findall('PARAM')) or len(params) not in REGISTRY['counts'].values() \
            or not set(OLD_IDS) <= set(params):
        raise AssertionError('wrong number of parameter IDs')
    return params, [
        ET.tostring(e) for e in root if e.tag != 'PARAM']


def main():
    baseline, candidate, work = map(Path, sys.argv[1:])
    baseline, candidate, work = baseline.resolve(), candidate.resolve(), work.resolve()
    work.mkdir(parents=True, exist_ok=False)
    legacy_fixture = work / 'od-drt-v4-law-marked.xml'
    legacy_fixture.write_text(law_marked_bytes(LEGACY.read_text()))
    for name, source, block, automation in [
        ('S1-512', S1, 512, []), ('S1-64', S1, 64, []),
        ('DI-512', DI, 512, []), ('DI-64', DI, 64, []), ('S2-64', S2, 64, []),
        ('DI-auto', DI, 64, ['--automate', 'odDrive=0:10', '--automate', 'drtDist=10:0']),
    ]:
        saved = work / (name + '-v7.xml')
        resaved = work / (name + '-resaved.xml')
        direct = render(baseline, work, name + '-direct', source, block, ['--params', str(PARAMS), *automation])
        loaded = render(candidate, work, name + '-loaded', source, block, ['--fixture-in', str(legacy_fixture), '--fixture-out', str(saved), *automation])
        reopened = render(candidate, work, name + '-reopened', source, block, ['--fixture-in', str(saved), '--fixture-out', str(resaved), *automation])
        if direct != loaded or loaded != reopened:
            raise AssertionError((name, {k: (direct[k], loaded[k], reopened[k]) for k in direct if direct[k] != loaded[k] or loaded[k] != reopened[k]}))
        if xml_state(saved) != xml_state(resaved):
            raise AssertionError('XML roundtrip differs: ' + name)
        a, b, c = [samples(work / (name + '-' + branch + '.wav')) for branch in ('direct', 'loaded', 'reopened')]
        ab, bc = difference(a, b), difference(b, c)
        print(name, 'direct/loaded', ab, 'loaded/reopened', bc, flush=True)
        if max(ab + bc) > 1e-5:
            raise AssertionError('audio difference exceeds -100 dBFS')
        if name == 'DI-512':
            for pedal in ('odOn', 'drtOn'):
                render(baseline, work, pedal + '-off', source, block, ['--params', str(PARAMS), '--set', pedal + '=0'])
                delta = difference(a, samples(work / (pedal + '-off.wav')))
                print(pedal + '-off', delta, flush=True)
                if min(delta) <= 1e-5:
                    raise AssertionError('pedal is ineffective')


if __name__ == '__main__':
    main()
