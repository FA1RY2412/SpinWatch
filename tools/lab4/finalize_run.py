#!/usr/bin/env python3
"""Wait for owned asynchronous exports, retain an SD copy, then analyze evidence.

Call after observing Simulator Stop. This script never stops a shared editor or
simulator and never releases a lease on the caller's behalf.
"""
import argparse
import datetime
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run', type=Path)
    args = parser.parse_args()
    run = args.run.resolve()
    config = json.loads((run / 'run.json').read_text())
    if not (run / 'collector.done').exists():
        raise SystemExit('Collector has not completed; save/stop it before finalization')
    expects_vcd = any(p['id'] == 'capture' for p in json.loads((run / 'diagram.json').read_text())['parts'])
    targets = [run / 'journal.img'] + ([run / 'capture.vcd'] if expects_vcd else [])
    deadline = time.monotonic() + 120
    previous = None
    stable_since = None
    while True:
        if all(p.exists() for p in targets) and not (run / 'journal.img.tmp').exists():
            state = [(p.stat().st_size, p.stat().st_mtime_ns) for p in targets]
            if state == previous:
                if stable_since is not None and time.monotonic() - stable_since >= 5:
                    break
            else:
                stable_since = time.monotonic()
                previous = state
        if time.monotonic() > deadline:
            (run / 'export-not-complete.json').write_text(json.dumps({'at': datetime.datetime.now().astimezone().isoformat(),
                'expected_vcd': expects_vcd, 'existing': [str(p) for p in targets if p.exists()]}, indent=2) + '\n')
            raise SystemExit('Native VCD or SD writeback not stable within the bound; keep window and evidence')
        time.sleep(1)
    errors = []
    for name, expected in config['input_sha256'].items():
        actual = hashlib.sha256((run / name).read_bytes()).hexdigest()
        if actual != expected:
            errors.append('Input changed during run: ' + name)
    if errors:
        raise SystemExit('\n'.join(errors))
    destination = run / 'journal-after.img'
    if destination.exists():
        if destination.read_bytes() != (run / 'journal.img').read_bytes():
            raise SystemExit('Refusing to replace a different journal-after.img')
    else:
        shutil.copy2(run / 'journal.img', destination)
    repo = Path(__file__).resolve().parents[2]
    integrity = run / 'sd-integrity.json'
    if not integrity.exists():
        subprocess.run([sys.executable, str(repo / 'tools/lab3_sd_image.py'), str(destination), '--output', str(integrity)], check=True)
    subprocess.run([sys.executable, str(Path(__file__).with_name('analyze_run.py')), str(run)], check=True)
    if config['kind'] == 'S2' and (run / 'S2.result.json').exists():
        result_path = run / 'S2.result.json'
        original = run / 'S2.collector-result.json'
        if not original.exists():
            shutil.copy2(result_path, original)
        result = json.loads(original.read_text())
        metrics = json.loads((run / 'metrics.json').read_text())
        media = json.loads(integrity.read_text())
        heap = metrics['os_heap']
        c_heap = [x.get('heap_peak') for x in metrics['loads']]
        result['final_validation'] = {
            'firmware_sha256': config['input_sha256']['firmware.elf'],
            'input_hashes_unchanged': True,
            'continuous_mcu_interval_ms': result.get('validated_interval_ms', result.get('interval_ms')),
            'clock_continuity_valid': result.get('continuous_interval_valid', False),
            'nominal_observation_valid': result.get('nominal_observation_valid', False),
            'final_metrics_complete': result.get('final_metrics_complete', False),
            'sd_valid_records_after_stop': len(media['records']),
            'sd_invalid_nonempty_slots': media['invalid_nonempty_slots'],
            'sd_sequences_unique': media['unique_sequences'],
            'os_heap_samples': heap,
            'os_heap_same_free_across_samples': len(heap) >= 2 and len({x.get('free') for x in heap}) == 1 if config['rtos'] else None,
            'c_heap_peak_samples': c_heap,
            'c_heap_nongrowing': bool(c_heap) and len(set(c_heap)) == 1,
            'counter_and_period_samples': metrics['periods'],
            'vcd': {k: v for k, v in metrics.get('vcd', {}).items() if k in ['sha256', 'end_ns', 'transitions']},
            'limits': ['Model timing; no physical oscillator or SD FTL guarantee.',
                       'SD writeback occurs after the selected interval; records must be matched by their MCU timestamps.']}
        result_path.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n')
    artifacts = {}
    for name in ['uart.raw', 'capture.vcd', 'journal-after.img', 'sd-integrity.json', 'metrics.json', 'run.json', 'run-state.json', 'S2.result.json', 'result.json']:
        p = run / name
        if p.exists():
            artifacts[name] = {'bytes': p.stat().st_size, 'sha256': hashlib.sha256(p.read_bytes()).hexdigest()}
    (run / 'export-verification.json').write_text(json.dumps({'at': datetime.datetime.now().astimezone().isoformat(),
        'input_hashes_unchanged': True, 'exports_stable': True, 'artifacts': artifacts}, indent=2) + '\n')
    print('Finalized', run.name)


if __name__ == '__main__':
    main()
