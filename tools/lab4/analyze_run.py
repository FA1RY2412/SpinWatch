#!/usr/bin/env python3
"""Derive metrics from this project's raw UART and scalar native Wokwi VCD.

All timestamps are MCU or simulation timestamps, never host arrival timestamps.
UART wire decoding is checked separately with sigrok on a retained short clip.
"""
from array import array
from bisect import bisect_left, bisect_right
from pathlib import Path
import argparse
import hashlib
import json
import re
import statistics


def summary(values):
    values = sorted(values)
    if not values:
        return {'n': 0}
    return {'n': len(values), 'min': values[0], 'avg': statistics.mean(values),
            'max': values[-1], 'p99': values[min(len(values) - 1, int(len(values) * .99))]}


def fields(line):
    result = {}
    for key, value in re.findall(r'(\w+)=([^\s]+)', line):
        try:
            result[key] = int(value)
        except ValueError:
            result[key] = value
    return result


def read_vcd(path):
    symbols, traces = {}, {}
    now = 0
    with path.open() as stream:
        for line in stream:
            if line.startswith('$timescale') and '1ns' not in line:
                raise ValueError('Expected native 1 ns VCD units')
            if line.startswith('$var'):
                row = line.split()
                if row[2] == '1':
                    symbols[row[3]] = row[4]
                    traces[row[4]] = (array('Q'), array('B'))
            elif line.startswith('#'):
                now = int(line[1:])
            elif line[0:1] in ['0', '1']:
                name = symbols.get(line[1:].strip())
                if name is None:
                    continue
                times, values = traces[name]
                value = int(line[0])
                if times and times[-1] == now:
                    values[-1] = value
                elif not values or values[-1] != value:
                    times.append(now)
                    values.append(value)
    return traces, now


def rising(trace):
    times, values = trace
    return [t for i, (t, v) in enumerate(zip(times, values)) if v and i and not values[i - 1]]


def pulses(trace):
    began = None
    result = []
    for when, value in zip(*trace):
        if value:
            began = when
        elif began is not None:
            result.append((began, when))
            began = None
    return result


def level(trace, when):
    i = bisect_right(trace[0], when) - 1
    return trace[1][i] if i >= 0 else 1


def duty(trace, start, end):
    when, high = start, level(trace, start)
    busy = 0
    for t, value in zip(*trace):
        if t <= start:
            continue
        if t > end:
            break
        if high:
            busy += t - when
        when, high = t, value
    if high:
        busy += end - when
    return busy * 100 / (end - start)


def uart_bytes(trace, end):
    bit = 1e9 / 115200
    busy_until = 0
    result = []
    errors = 0
    times, values = trace
    for i in range(1, len(times)):
        start = times[i]
        if values[i] != 0 or values[i - 1] != 1 or start < busy_until or start < 1000:
            continue
        if start + 10 * bit > end:
            break
        if level(trace, start + bit * .5) != 0:
            continue
        value = sum(level(trace, start + bit * (n + 1.5)) << n for n in range(8))
        if level(trace, start + bit * 9.5) != 1:
            errors += 1
        else:
            result.append((round(start), round(start + 10 * bit), value))
        busy_until = start + bit * 9.9
    return result, errors


def uart_lines(decoded):
    result, pending, start = [], bytearray(), None
    for began, end, byte in decoded:
        if start is None:
            start = began
        if byte == 10:
            result.append({'start_ns': start, 'end_ns': end,
                           'text': pending.decode(errors='replace').strip()})
            pending, start = bytearray(), None
        elif byte != 13:
            pending.append(byte)
    return result


def analyze(folder):
    raw_file = folder / 'uart.raw'
    if not raw_file.exists():
        raw_file = folder / 'pilot.uart.txt'
    raw = raw_file.read_text(errors='replace').replace('\\r\\n', '')
    lines = raw.splitlines()
    result = {'uart_sha256': hashlib.sha256(raw_file.read_bytes()).hexdigest(),
              'firmware_sha256': hashlib.sha256((folder / 'firmware.elf').read_bytes()).hexdigest(),
              'source': re.findall(r'SpinWatch build=([^\s]+)', raw),
              'stats': [fields(x) for x in lines if x.startswith('STAT ')],
              'periods': [fields(x) for x in lines if x.startswith('PERIOD ')],
              'loads': [fields(x) for x in lines if x.startswith('LOAD ')],
              'stores': [fields(x) for x in lines if x.startswith('STORE ')],
              'os_heap': [fields(x) for x in lines if x.startswith('OS_HEAP ')],
              'tasks': [fields(x) for x in lines if x.startswith('TASK ')],
              'os_costs': [fields(x) for x in lines if x.startswith('OS_COST ')],
              'os_experiments': [fields(x) for x in lines if x.startswith(('OS_PI ', 'OS_LOW ', 'OS_QUEUE ', 'OS_STARVE ', 'OS_STACK '))],
              'errors': [x for x in lines if x.startswith(('error ', 'FATAL '))],
              'button_log': [fields(x) for x in lines if x.startswith('BTN ')],
              'export_begin': raw.count('export begin '), 'export_end': raw.count('export end'),
              'episode_rises': len(re.findall(r'episode_edge ms=\d+ active=1', raw)),
              'episode_falls': len(re.findall(r'episode_edge ms=\d+ active=0', raw)),
              'boot': [x for x in lines if x.startswith(('SpinWatch ', 'BOOT ', 'selftest '))]}
    vcd = folder / 'capture.vcd'
    if vcd.exists():
        traces, end = read_vcd(vcd)
        result['vcd'] = {'sha256': hashlib.sha256(vcd.read_bytes()).hexdigest(),
                         'end_ns': end, 'transitions': {k: len(v[0]) for k, v in traces.items()}}
        busy_name = 'BUSY' if 'BUSY' in traces else ('TASK0' if not json.loads((folder/'run.json').read_text())['rtos'] and 'TASK0' in traces else None)
        if busy_name:
            result['vcd']['busy_windows'] = {
                name:{'start_ns':int(lo*1e9),'end_ns':min(int(hi*1e9),end),
                      'busy_percent':duty(traces[busy_name],int(lo*1e9),min(int(hi*1e9),end))}
                for name,lo,hi in [('S1',5,65),('S3',110,190)] if end>lo*1e9}
        if 'TASK0' in traces and 'TASK1' in traces and json.loads((folder/'run.json').read_text())['rtos']:
            task_windows = {}
            for name, lo, hi in [('S1', 5, 65), ('S3', 110, 190)]:
                start, stop = int(lo*1e9), min(int(hi*1e9), end)
                if stop <= start:
                    continue
                a, b = traces['TASK0'], traces['TASK1']
                edges = sorted(set(a[0][bisect_right(a[0],start):bisect_left(a[0],stop)]) |
                               set(b[0][bisect_right(b[0],start):bisect_left(b[0],stop)]))
                totals = [0, 0, 0, 0]
                previous = start
                task = level(a,start) | (level(b,start)<<1)
                timeline = []
                for when in edges + [stop]:
                    totals[task] += when-previous
                    if name == 'S3' and previous < start+100000000:
                        timeline.append({'start_ns':previous,'end_ns':when,'task':task})
                    task = level(a,when) | (level(b,when)<<1)
                    previous = when
                task_windows[name] = {'start_ns':start,'end_ns':stop,
                    'gross_us':dict(zip(['control','console','writer','idle'],[x/1000 for x in totals])),
                    'percent':dict(zip(['control','console','writer','idle'],[x*100/(stop-start) for x in totals])),
                    'trace_first100ms':timeline,
                    'limits':'GPIO task identity includes interrupt and switch overhead charged to the current identity; not pure instruction time.'}
            result['vcd']['task_windows'] = task_windows
        for name in ['IMU', 'TICK', 'WAKE', 'STORE']:
            if name in traces:
                p = pulses(traces[name])
                result['vcd'][name + '_duration_us'] = summary([(b - a) / 1000 for a, b in p if a > 1e9])
        if 'IMU' in traces:
            times = rising(traces['IMU'])
            for name, lo, hi in [('S1', 5, 65), ('S3', 110, 190), ('journal', 251, 254)]:
                selected = [t for t in times if lo * 1e9 <= t <= hi * 1e9]
                intervals = [(b - a) / 1e6 for a, b in zip(selected, selected[1:])]
                result['vcd']['imu_' + name + '_interval_ms'] = summary(intervals)
                result['vcd']['imu_' + name + '_gaps_gt20ms'] = sum(x > 20 for x in intervals)
        if 'BUTTON' in traces and 'ACK' in traces:
            buttons, acks = rising(traces['BUTTON']), rising(traces['ACK'])
            export = pulses(traces['EXPORT']) if 'EXPORT' in traces else []
            groups = []
            for start, finish in export:
                if not groups or start - groups[-1][1] > 100e6:
                    groups.append([start, finish])
                else:
                    groups[-1][1] = finish
            pairs = []
            for button in buttons:
                i = bisect_left(acks, button)
                if i >= len(acks) or acks[i] - button > 100e6:
                    continue
                inside = any(a + 2e6 <= button and acks[i] <= b - 2e6 for a, b in groups)
                pairs.append({'button_ns': button, 'ack_ns': acks[i],
                              'latency_ms': (acks[i] - button) / 1e6, 'inside_export': inside})
            result['vcd']['button_edges'] = len(buttons)
            result['vcd']['ack_edges'] = len(acks)
            result['vcd']['button_pairs'] = pairs
            result['vcd']['button_all_latency_ms'] = summary([p['latency_ms'] for p in pairs])
            result['vcd']['button_inside_export_latency_ms'] = summary([p['latency_ms'] for p in pairs if p['inside_export']])
            result['vcd']['export_groups'] = groups
        if 'TASK0' in traces and (folder / 'run.json').exists():
            config = json.loads((folder / 'run.json').read_text())
            if config['variant'] == 'lab3':
                result['vcd']['busy_S1_pct'] = duty(traces['TASK0'], 5e9, 65e9) if end > 65e9 else None
                result['vcd']['busy_S3_pct'] = duty(traces['TASK0'], 110e9, 190e9) if end > 190e9 else None
        rx_name = 'RX' if 'RX' in traces else 'UART_RX'
        if rx_name in traces:
            decoded, errors = uart_bytes(traces[rx_name], end)
            rx = uart_lines(decoded)
            result['vcd']['rx_stop_errors'] = errors
            result['vcd']['rx_lines'] = rx
        else:
            rx = []
        if 'TX' in traces:
            decoded, errors = uart_bytes(traces['TX'], end)
            tx = uart_lines(decoded)
            result['vcd']['tx_stop_errors'] = errors
            (folder / 'tx-decoded.txt').write_text('\n'.join(x['text'] for x in tx) + '\n')
            # A status line contains the MCU handling timestamp. Match it to a
            # received status command near that timestamp, keeping wire completion.
            status_rx = [x for x in rx if x['text'] == 'status' and 110e9 <= x['end_ns'] <= 190e9]
            status_tx = [(fields(x['text']).get('ms'), x) for x in tx if x['text'].startswith('status ms=')]
            used, pairs = set(), []
            for received in status_rx:
                candidates = [(abs(ms * 1e6 - received['end_ns']), index, row)
                              for index, (ms, row) in enumerate(status_tx)
                              if isinstance(ms, int) and index not in used and
                              abs(ms * 1e6 - received['end_ns']) < 20e6 and row['end_ns'] >= received['end_ns']]
                if candidates:
                    _, index, row = min(candidates)
                    used.add(index)
                    pairs.append({'rx_end_ns': received['end_ns'], 'tx_end_ns': row['end_ns'],
                                  'latency_ms': (row['end_ns'] - received['end_ns']) / 1e6,
                                  'status': row['text']})
            result['vcd']['status_S3_inputs'] = len(status_rx)
            result['vcd']['status_S3_wire_pairs'] = pairs
            result['vcd']['status_S3_wire_latency_ms'] = summary([p['latency_ms'] for p in pairs])
            result['vcd']['status_S3_unmatched'] = len(status_rx) - len(pairs)
    target = folder / 'metrics.json'
    target.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n')
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run', type=Path)
    args = parser.parse_args()
    result = analyze(args.run.resolve())
    print(json.dumps({'firmware': result['firmware_sha256'], 'exports': result['export_end'],
                      'errors': len(result['errors']), 'vcd': result.get('vcd', {}).get('end_ns')}))
