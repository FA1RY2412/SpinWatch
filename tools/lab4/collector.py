#!/usr/bin/env python3
"""One owned RFC2217 run, MCU-based schedule, bounded collection and validation.

The simulator is stopped separately after collection, so asynchronous native VCD
and SD writeback can finish. Host elapsed time is used only to estimate waiting.
"""
import argparse
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import socket
import time
import serial


def save(path, value):
    temp = path.with_suffix(path.suffix + '.tmp')
    temp.write_text(json.dumps(value, ensure_ascii=False, indent=2) + '\n')
    temp.replace(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run', type=Path)
    args = parser.parse_args()
    folder = args.run.resolve()
    config = json.loads((folder / 'run.json').read_text())
    process_started = time.monotonic()
    privacy_file = folder / 'privacy-pre-run.json'
    if not privacy_file.exists():
        raise SystemExit('Check effective Privacy Mode in this window before collection/Start')
    privacy = json.loads(privacy_file.read_text())
    if privacy.get('effective_wokwi.hidePersonalInfo') is not True or privacy.get('native_ui_effective') is not True:
        raise SystemExit('Privacy Mode evidence must confirm effective=true')
    if (folder / 'uart.raw').exists():
        raise SystemExit('Refusing to overwrite a previous run')
    (folder / 'collector.pid').write_text(str(os.getpid()) + '\n')
    state = {'pid': os.getpid(), 'started': datetime.datetime.now().astimezone().isoformat(),
             'connected': False, 'commands': [], 'boot_count': 0, 'faults': [],
             'status_count': 0, 'max_status_gap_ms': 0, 'start_ms': None,
             'last_ms': None, 'observing_start_ms': None, 'non_observing': [],
             'stats_completed': 0, 'store_rows': 0, 'os_cost_rows': 0, 'done': False}
    for name, expected in config['input_sha256'].items():
        actual = hashlib.sha256((folder / name).read_bytes()).hexdigest()
        if actual != expected:
            raise SystemExit('Input hash mismatch: ' + name)
    schedule = config.get('schedule', [])
    sent = set()
    partial = b''
    last_saved = time.monotonic()
    connected_at = None
    first_model_at = None
    finish_at = None
    ready = False
    stats_end = 0
    queued_end = False
    final_targets = None
    manual_at = 0
    connect_deadline = process_started + min(600, config.get('host_timeout_seconds', 43200))
    while True:
        try:
            connection = serial.serial_for_url('rfc2217://127.0.0.1:%d' % config['port'],
                                               baudrate=115200, timeout=.05)
            break
        except (serial.SerialException, socket.error):
            if time.monotonic() > connect_deadline:
                state['blocker'] = 'RFC2217 did not open within 10 minutes'
                state['done'] = True
                state['ended'] = datetime.datetime.now().astimezone().isoformat()
                save(folder / 'result.json', state)
                save(folder / 'run-state.json', state)
                (folder / 'collector.done').write_text('done; no RFC2217 connection\n')
                return
            time.sleep(.25)
    state['connected'] = True
    connected_at = time.monotonic()

    def send(command, reason):
        payload = command.encode() + b'\n'
        connection.write(payload)
        event = {'command': command, 'reason': reason, 'at_mcu_ms': state['last_ms'],
                 'host_monotonic': time.monotonic()}
        state['commands'].append(event)
        with (folder / 'sent.ndjson').open('a') as events:
            events.write(json.dumps(event, ensure_ascii=False) + '\n')

    try:
        with (folder / 'uart.raw').open('xb') as raw:
            while not (folder / 'collector.stop').exists():
                data = connection.read(connection.in_waiting or 1)
                if data:
                    raw.write(data)
                    raw.flush()
                    partial += data
                    lines = partial.split(b'\n')
                    partial = lines.pop()
                    for block in lines:
                        line = block.decode(errors='replace').strip()
                        if 'SpinWatch build=' in line:
                            state['boot_count'] += 1
                            state['banner'] = line
                            ready = True
                            if config.get('autostart'):
                                send('start', 'initial nominal session')
                        match = re.search(r'state ms=(\d+) value=observing', line)
                        if match and state['observing_start_ms'] is None:
                            state['observing_start_ms'] = int(match.group(1))
                            if config['kind'] == 'S2':
                                state['start_ms'] = state['observing_start_ms']
                        match = re.search(r'status ms=(\d+) state=(\w+)', line)
                        if match:
                            ms = int(match.group(1))
                            if state['last_ms'] is not None:
                                gap = ms - state['last_ms']
                                if gap < 0:
                                    state['faults'].append('MCU clock went backwards: ' + line)
                                state['max_status_gap_ms'] = max(state['max_status_gap_ms'], gap)
                            state['last_ms'] = ms
                            state['last_state'] = match.group(2)
                            state['status_count'] += 1
                            if state['start_ms'] is None and config['kind'] != 'S2':
                                state['start_ms'] = ms
                            if first_model_at is None:
                                first_model_at = (ms, time.monotonic())
                            if config['kind'] == 'S2':
                                if match.group(2) == 'observing' and state['observing_start_ms'] is None:
                                    state['observing_start_ms'] = ms
                                    state['start_ms'] = ms
                                    state['start_source'] = 'first observed status; conservative when edge not received'
                                elif match.group(2) != 'observing':
                                    state['non_observing'].append({'ms': ms, 'state': match.group(2)})
                                if state['start_ms'] is None and ms-first_model_at[0] >= 10000:
                                    state['start_ms'] = first_model_at[0]
                                    state['start_source'] = 'bounded collection fallback; observing not yet established'
                        if 'FATAL ' in line or line.startswith('error ') or 'value=fault' in line:
                            state['faults'].append(line)
                            if 'FATAL ' in line:
                                state['fatal'] = line
                                if config.get('stop_on_fatal', True):
                                    finish_at = time.monotonic() + 1
                        if 'OS_DONE ' in line:
                            state['os_done'] = line
                            finish_at = time.monotonic() + 1
                        if 'OS_STACK returned_without_hook=1' in line:
                            state['os_done'] = line
                            finish_at = time.monotonic() + 1
                        if line.startswith('STORE '):
                            state['last_store'] = line
                            state['store_rows'] += 1
                            stats_end += 1
                        if line.startswith('LOAD '):
                            state['stats_completed'] += 1
                        if line.startswith('OS_COST '):
                            state['os_cost_rows'] += 1
                        if line.startswith('OS_HEAP '):
                            state['last_os_heap'] = line
                        if line.startswith('TASK '):
                            state.setdefault('tasks', {})[line.split()[1]] = line
                        if ready and state['last_ms'] is not None:
                            for i, item in enumerate(schedule):
                                if i not in sent and state['last_ms'] >= item['ms']:
                                    send(item['command'], item.get('reason', 'MCU schedule'))
                                    sent.add(i)
                manual = folder / 'commands.ndjson'
                if manual.exists():
                    rows = manual.read_text().splitlines()
                    for row in rows[manual_at:]:
                        item = json.loads(row)
                        send(item['command'], item.get('reason', 'additional required check'))
                        manual_at += 1
                elapsed = None
                if state['last_ms'] is not None and state['start_ms'] is not None:
                    elapsed = state['last_ms'] - state['start_ms']
                    state['interval_ms'] = elapsed
                    if elapsed >= 180000 and not (folder / 'checkpoint-3min.json').exists():
                        speed = ((state['last_ms'] - first_model_at[0]) / 1000 /
                                 (time.monotonic() - first_model_at[1]))
                        checkpoint = dict(state, model_seconds_per_host_second=speed,
                                          estimated_remaining_host_seconds=max(0, (config['duration_ms'] - elapsed) / 1000 / speed))
                        save(folder / 'checkpoint-3min.json', checkpoint)
                    if elapsed >= config['duration_ms'] and not queued_end:
                        queued_end = True
                        state['validated_end_ms'] = state['last_ms']
                        state['validated_interval_ms'] = state['last_ms'] - state['start_ms']
                        if config.get('final_commands', True):
                            final_targets = {'stats_completed': state['stats_completed'] + 1,
                                             'store_rows': state['store_rows'] + 2,
                                             'os_cost_rows': state['os_cost_rows'] + (3 if config.get('rtos') else 0)}
                            send('stats', 'final counters after measured interval')
                            send('store', 'final journal state')
                            if config.get('rtos'):
                                send('tasks', 'final runtime/stack/heap')
                        finish_at = time.monotonic() + 12
                if final_targets and all(state[key] >= target for key, target in final_targets.items()):
                    state['final_metrics_complete'] = True
                    break
                if finish_at is not None and time.monotonic() >= finish_at:
                    break
                if time.monotonic() - process_started > config.get('host_timeout_seconds', 43200):
                    state['blocker'] = 'bounded host deadline reached'
                    break
                if time.monotonic() - last_saved >= 3:
                    save(folder / 'run-state.json', state)
                    last_saved = time.monotonic()
    except (serial.SerialException, socket.error) as error:
        state['disconnect'] = str(error)
    finally:
        connection.close()
        state['done'] = True
        state['ended'] = datetime.datetime.now().astimezone().isoformat()
        state['elapsed_host_seconds'] = time.monotonic() - connected_at
        state['uart_sha256'] = hashlib.sha256((folder / 'uart.raw').read_bytes()).hexdigest()
        state['continuous_interval_valid'] = (state.get('interval_ms', -1) >= config['duration_ms'] and
                                              state['boot_count'] == 1 and not state.get('disconnect') and
                                              not state.get('blocker') and state['max_status_gap_ms'] <= 3000)
        state['functional_errors_present'] = bool(state['faults'])
        state.setdefault('final_metrics_complete', not config.get('final_commands', True))
        state['nominal_observation_valid'] = bool(state['observing_start_ms'] is not None and
            not [x for x in state['non_observing'] if x['ms'] >= state['observing_start_ms']] and not state['faults'])
        save(folder / 'run-state.json', state)
        save(folder / ('S2.result.json' if config['kind'] == 'S2' else 'result.json'), state)
        (folder / 'collector.done').write_text('done\n')


if __name__ == '__main__':
    main()
