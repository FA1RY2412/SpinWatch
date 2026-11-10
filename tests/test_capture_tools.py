"""Focused checks for the capture adapters; no simulator connection required."""
import importlib.util
import json
import sys
import tempfile
from pathlib import Path

def load(name, source):
    spec=importlib.util.spec_from_file_location(name,source)
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module);return module

root=Path(__file__).resolve().parents[1]
vcd=load('spin_vcd',root/'tools/analyze_vcd.py')
traces,end=vcd.read_vcd(root/'docs/captures/lab3/final/s3-actual.vcd')
assert end==339829794150 and len(traces['BUTTON'][0])==155 and len(traces['ACK'][0])==155
capture=load('spin_serial',root/'tools/serial_capture.py')
class Port:
    in_waiting=0
    def __init__(self):self.writes=[]
    def __enter__(self):return self
    def __exit__(self,*args):pass
    def write(self,b):self.writes.append(b)
    def read(self,n):return b''
port=Port();capture.serial.serial_for_url=lambda *a,**kw:port
with tempfile.TemporaryDirectory() as td:
    output=Path(td)/'capture.txt'; schedule=Path(td)/'commands.json';schedule.write_text(json.dumps([{'after_seconds':0,'text':'status'}]))
    old=sys.argv;sys.argv=['serial_capture','--port','4603','--output',str(output),'--seconds','0.01','--schedule',str(schedule)]
    try:capture.main()
    finally:sys.argv=old
    meta=json.loads(output.with_suffix('.session.json').read_text())
    assert port.writes==[b'status\n'] and meta['sent']==1 and meta['state']=='complete'
print('VCD adapter and scheduled serial capture passed')
