#!/usr/bin/env python3
"""Inspect real scalar captures and retain the source hash and absolute times."""
import argparse
from array import array
from bisect import bisect_right
import gzip
import hashlib
import json
from pathlib import Path


def read_vcd(path):
    """Load scalar transitions through vcdvcd; timestamps remain in 1 ns units."""
    from vcdvcd import VCDVCD
    import tempfile
    if path.suffix == '.gz':
        with gzip.open(path, 'rb') as source, tempfile.NamedTemporaryFile(suffix='.vcd') as tmp:
            import shutil
            shutil.copyfileobj(source, tmp); tmp.flush()
            vcd = VCDVCD(tmp.name)
    else:
        vcd = VCDVCD(str(path))
    if vcd.timescale['unit'] != 'ns' or vcd.timescale['magnitude'] != 1:
        raise ValueError('Only observed 1 ns scalar VCD captures are supported')
    traces = {}
    for signal in vcd.signals:
        name = signal.rsplit('.', 1)[-1]
        item = vcd[signal]
        if item.size != '1':
            continue
        if name in traces:
            raise ValueError('Duplicate scalar signal name: ' + name)
        times, values = array('Q'), array('B')
        for when, state in item.tv:
            if state not in ('0', '1'):
                continue
            value = int(state)
            if times and times[-1] == when:
                values[-1] = value
            elif not times or values[-1] != value:
                times.append(when); values.append(value)
        traces[name] = times, values
    return traces, vcd.endtime


def at(trace, time):
    times, values = trace
    index = bisect_right(times, time) - 1
    if index < 0:
        raise ValueError('Capture has no observed initial state for requested sample')
    return values[index]


def pulses(trace):
    rising, result = None, []
    for time, value in zip(*trace):
        if value:
            rising = time
        elif rising is not None:
            result.append({'start_ns': rising, 'width_ns': time-rising})
            rising = None
    return result


def clip(traces, source, output, start, end):
    if not 0 <= start < end:
        raise ValueError('Invalid interval')
    symbols = {name: chr(33+index) for index, name in enumerate(traces)}
    lines = ['$version Observed VCD window $end', '$timescale 1ns $end', '$scope module logic $end']
    lines += [f'$var wire 1 {symbols[name]} {name} $end' for name in traces]
    lines += ['$upscope $end', '$enddefinitions $end', '#0']
    lines += [f'{at(trace, start)}{symbols[name]}' for name, trace in traces.items()]
    events = sorted((time-start, symbols[name], value) for name, trace in traces.items()
                    for time, value in zip(*trace) if start < time <= end)
    previous = None
    for time, symbol, value in events:
        if time != previous:
            lines.append(f'#{time}')
            previous = time
        lines.append(f'{value}{symbol}')
    lines.append(f'#{end-start}')
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text('\n'.join(lines)+'\n')
    output.with_suffix('.origin.json').write_text(json.dumps({
        'source': source.name, 'source_sha256': hashlib.sha256(source.read_bytes()).hexdigest(),
        'start_ns': start, 'end_ns': end,
        'output_sha256': hashlib.sha256(output.read_bytes()).hexdigest()}, indent=2)+'\n')


def analyze(source, output, windows):
    """Summarize scalar transitions; use sigrok for UART and I2C decoding."""
    traces, end = read_vcd(source)
    data = {'source': source.name, 'sha256': hashlib.sha256(source.read_bytes()).hexdigest(),
            'end_ns': end, 'transitions': {name: len(trace[0]) for name, trace in traces.items()},
            'pulses': {name: pulses(trace) for name, trace in traces.items()},
            'protocol_decode': 'Use sigrok-cli UART/I2C protocol decoders; no protocol pass inferred.'}
    output.parent.mkdir(parents=True, exist_ok=True)
    target = output.with_suffix('.json')
    with target.open('x') as stream:
        json.dump(data, stream, indent=2)
        stream.write('\n')
    for window in windows:
        name, start_ms, end_ms = window.split(':')
        clip(traces, source, output.parent/(name+'.vcd'), round(float(start_ms)*1e6), round(float(end_ms)*1e6))
    print(json.dumps({'end_ns': end, 'transitions': data['transitions']}))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('source', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--window', action='append', default=[], help='name:start_ms:end_ms')
    args = parser.parse_args()
    analyze(args.source, args.output, args.window)
