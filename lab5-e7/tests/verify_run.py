"""Verify E7 against its original SD, final SD, UARTs, ELF and timing trace."""
from pathlib import Path
import hashlib,json,re,statistics,struct,zlib
root=Path(__file__).resolve().parents[2]
b=root/'docs/evidence/lab5-e7'
run=b/'final-e7'
original=root/'docs/evidence/lab5-e6/check-e6/local/demo/spinwatch-episodes.img'
after=run/'local/demo/spinwatch-episodes.img'
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def records(img):
    rows=[]
    for slot in range(128):
        off=(32+2*slot)*512
        d,c=img[off:off+512],img[off+512:off+1024]
        magic,version,seq,session,start,duration,peak,reason=struct.unpack_from('<6IiI',d)
        crc=zlib.crc32(d[:508])
        assert (magic,version)==(0x335a5753,1) and reason<=7
        assert struct.unpack_from('<I',d,508)[0]==crc
        assert struct.unpack_from('<4I',c)==(0x43455753,seq,crc,seq^0xffffffff)
        assert struct.unpack_from('<I',c,508)[0]==zlib.crc32(c[:508])
        rows.append([seq,session,start,duration,peak,reason])
    return sorted(rows)
def check_uart(path,expected):
    s=path.read_bytes()
    actual=[list(map(int,m)) for m in re.findall(rb'(?m)^persist seq=(\d+) session=(\d+) start=(\d+) duration=(\d+) peak_mdps=(-?\d+) reason=(\d+)\r?$',s)]
    assert actual==expected and s.count(b'journal end')==1
    assert s.count(('journal begin next='+str(expected[-1][0]+1)).encode())==1
before=original.read_bytes();final=after.read_bytes()
old,new=records(before),records(final)
assert old==json.loads((root/'docs/evidence/lab5-events/journal-reference.json').read_text())['rows']
assert new==old[1:]+[[174,7,45678,321,-81234,0]]
check_uart(run/'journal.raw',old);check_uart(run/'committed.raw',new)
assert b'next=175 recovered=128 durable=1 pending=0 corrupt=0 rejected=0 errors=0' in (run/'committed.raw').read_bytes()
changed=[i for i in range(len(final)//512) if before[i*512:(i+1)*512]!=final[i*512:(i+1)*512]]
assert len(changed)==2 and changed[1]==changed[0]+1 and 32<=changed[0]<287
assert len(before)==len(final)
for n in ['firmware.elf','firmware.hex']:assert sha(b/'build'/n)==sha(run/'firmware/measured'/n)
assert sha(root/'docs/evidence/lab5-e6/build/firmware.elf')=='1562deb998bfb02a9e49d0651ade71c2dae239f7792a3dfa2cf361e6104621b6'
trace=next((run/'local/demo').glob('export-*.vcd'))
time=0;previous=None;starts=[]
assert '$var wire 1 ! IMU $end' in trace.read_bytes()[:600].decode()
for line in trace.read_text().splitlines():
    if line.startswith('#'):time=int(line[1:])
    elif line in ('0!','1!'):
        if line=='1!' and previous=='0!' and 26.5e9<=time<28e9: starts.append(time)
        previous=line
dt=[(y-x)/1e6 for x,y in zip(starts,starts[1:])]
assert dt
paths=[b/'full-build.log',b/'host-final.log',b/'host-registers.log',b/'offer.gdb',b/'offer.log',b/'resume.log',b/'build/firmware.elf',run/'journal.raw',run/'write-read.raw',run/'committed.raw',after,trace,run/'local/demo/recording.vcd']
audit=dict(revision='SpinWatch-QP816-E7',elf=sha(b/'build/firmware.elf'),flash=31600,ram=12216,ram_free=72,command='powershell -NoProfile -ExecutionPolicy Bypass -File lab5-e7/build.ps1',changed_lba=changed,sd_before=sha(original),sd_after=sha(after),uart_rows_before=len(old),uart_rows_after=len(new),last_row=new[-1],injection='GDB offered one episode in the Control pending queue; original sensor threshold was not the stimulus. GDB detach unsupported, continue resumed execution.',imu_vcd=dict(window_seconds=[26.5,28],intervals=len(dt),min_ms=min(dt),mean_ms=statistics.mean(dt),max_ms=max(dt),gaps_gt20=sum(x>20 for x in dt)),scope='Short run; no S3, no SPI clock or CS logic-analyzer channels; SPI flags verified by register fixture, media CRC and readback verified on simulator.',remaining=['coordinated 3-5 project S1/S2/S3 reference series and stack, queue, IRQ and load limits','owner video and acceptance'],files={str(p.relative_to(b)):sha(p) for p in paths})
(b/'audit.json').write_text(json.dumps(audit,indent=2))
print(json.dumps({k:audit[k] for k in ['elf','changed_lba','imu_vcd']},indent=2))
