"""Analyze real MCU-timestamped UART records. Never fill absent measurements."""
from pathlib import Path
import argparse
import hashlib
import json
import re
import statistics

parser=argparse.ArgumentParser()
parser.add_argument('uart',type=Path)
parser.add_argument('--output',type=Path,required=True)
args=parser.parse_args()
if args.output.exists():raise SystemExit('Choose a new output; keep previous results')
raw=args.uart.read_bytes()
lines=raw.decode(errors='replace').splitlines()
def fields(line):
    return {k:int(v) if re.fullmatch(r'-?\d+',v) else v for k,v in re.findall(r'(\w+)=([^\s]+)',line)}
def summary(values):
    return None if not values else {'n':len(values),'min':min(values),'avg':statistics.mean(values),
                                  'max':max(values),'p99':sorted(values)[max(0,(99*len(values)+99)//100-1)]}
buttons=[fields(s) for s in lines if s.startswith('BTN ')]
commands=[fields(s) for s in lines if s.startswith('CMD ')]
statistics_rows=[fields(s) for s in lines if s.startswith('STAT ')]
periods=[fields(s) for s in lines if s.startswith('PERIOD ')]
loads=[fields(s) for s in lines if s.startswith('LOAD ')]
stores=[fields(s) for s in lines if s.startswith('STORE ')]
status=[fields(s) for s in lines if s.startswith('status ')]
observing=[r for r in status if r.get('state')=='observing']
button_full=summary([(r['done_us']-r['raw_us'])&0xffffffff for r in buttons])
post_confirm=summary([r['post_ms']*1000+((r['done_us']-r['ack_us'])&0xffffffff) for r in buttons])
short_status=summary([(r['done_us']-r['rx_us'])&0xffffffff for r in commands if r['name']=='status'])
report={'uart':str(args.uart.resolve()),'sha256':hashlib.sha256(raw).hexdigest(),
        'bytes':len(raw),'lines':len(lines),
        'build_banners':[s for s in lines if s.startswith('SpinWatch build=')],
        'stats':statistics_rows,'periods':periods,'load':loads,'store':stores,
        'button_edge_to_action_done_us':button_full,'button_after_observed_debounce_us':post_confirm,
        'status_newline_ISR_to_reply_queued_us':short_status,
        'status_span_ms':status[-1]['ms']-status[0]['ms'] if len(status)>1 else None,
        'observing_status_span_ms':observing[-1]['ms']-observing[0]['ms'] if len(observing)>1 else None,
        'checks':{'button_30_events':len(buttons)>=30,
                  'periodic_thousands':any(r['name']=='imu' and r['n']>=1000 for r in statistics_rows),
                  'hour_observing_status_span':len(observing)>1 and observing[-1]['ms']-observing[0]['ms']>=3600000,
                  'FR05_observed_after_debounce_max_le_50ms':None if post_confirm is None else post_confirm['max']<=50000,
                  'FR09_reply_wire_complete':None},
        'limits':['MCU times only; host arrival times are not used.',
                  'CMD done_us means response queued. Wire completion must be checked in UART VCD.',
                  'A mean derived from sum/n is rounded down by firmware.',
                  'No S1/S2/S3 pass is inferred from a filename or host test.']}
args.output.parent.mkdir(parents=True,exist_ok=True)
args.output.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n')
print(json.dumps(report['checks'],indent=2))
