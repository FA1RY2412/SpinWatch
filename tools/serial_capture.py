"""Capture SpinWatch UART bytes and timestamp scheduled commands over RFC2217.

The transport uses pyserial (BSD-3-Clause); records are not simulation timing.
"""
import argparse
import json
import time
from datetime import datetime, timezone
from pathlib import Path
import serial

def main():
    p = argparse.ArgumentParser()
    p.add_argument('--port', type=int, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--seconds', type=float, default=65)
    p.add_argument('--schedule', type=Path)
    a = p.parse_args()
    schedule = json.loads(a.schedule.read_text()) if a.schedule else []
    if any(schedule[i]['after_seconds'] > schedule[i+1]['after_seconds'] for i in range(len(schedule)-1)):
        p.error('schedule must be chronological')
    if a.seconds <= 0: p.error('seconds must be positive')
    a.output.parent.mkdir(parents=True, exist_ok=True)
    meta = {'started_at': datetime.now(timezone.utc).isoformat(), 'port': a.port, 'events': []}
    index = 0; start = time.monotonic()
    try:
        with a.output.open('xb') as out, serial.serial_for_url(f'rfc2217://localhost:{a.port}', baudrate=115200, timeout=.05) as conn:
            while (elapsed := time.monotonic() - start) < a.seconds:
                while index < len(schedule) and elapsed >= schedule[index]['after_seconds']:
                    command = schedule[index]['text']; conn.write((command+'\n').encode('utf-8'))
                    meta['events'].append({'wall_seconds': elapsed, 'command': command}); index += 1
                data = conn.read(conn.in_waiting or 1)
                if data: out.write(data); out.flush()
        meta['state'] = 'complete'
    except Exception as exc:
        meta.update(state='failed', error=str(exc)); raise
    finally:
        meta.update(ended_at=datetime.now(timezone.utc).isoformat(), scheduled=len(schedule), sent=index)
        a.output.with_suffix('.session.json').write_text(json.dumps(meta, ensure_ascii=False, indent=2)+'\n')
if __name__ == '__main__': main()
