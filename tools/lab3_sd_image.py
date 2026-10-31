"""Read-only check of SpinWatch's dedicated raw SD journal."""
from pathlib import Path
import argparse
import hashlib
import json
import struct
import zlib

parser=argparse.ArgumentParser()
parser.add_argument('image',type=Path)
parser.add_argument('--output',type=Path,required=True)
args=parser.parse_args()
if args.output.exists():raise SystemExit('Refusing to overwrite an integrity result')
raw=args.image.read_bytes();records=[];invalid=[]
for slot in range(128):
    begin=(32+2*slot)*512;data=raw[begin:begin+512];commit=raw[begin+512:begin+1024]
    if len(data)!=512 or len(commit)!=512:raise SystemExit('Image is too short')
    if data==b'\xff'*512 or data==b'\0'*512:continue
    tag,version,seq,session,start,duration,peak,reason=struct.unpack('<6IiI',data[:32])
    crc=struct.unpack_from('<I',data,508)[0]
    ctag,cseq,ccrc,inverse=struct.unpack('<4I',commit[:16])
    valid=(tag==0x335a5753 and version==1 and seq>0 and reason<=7 and
           crc==zlib.crc32(data[:508]) and ctag==0x43455753 and cseq==seq and
           ccrc==crc and inverse==(seq^0xffffffff) and
           struct.unpack_from('<I',commit,508)[0]==zlib.crc32(commit[:508]))
    if valid:records.append({'slot':slot,'seq':seq,'session':session,'start_ms':start,
                            'duration_ms':duration,'peak_mdps':peak,'reason':reason})
    else:invalid.append(slot)
records.sort(key=lambda r:r['seq'])
report={'image':str(args.image.resolve()),'sha256':hashlib.sha256(raw).hexdigest(),
        'bytes':len(raw),'records':records,'invalid_nonempty_slots':invalid,
        'unique_sequences':len({r['seq'] for r in records})==len(records),
        'note':'CRC/commit integrity of this image only; no physical power-loss or FTL guarantee.'}
args.output.parent.mkdir(parents=True,exist_ok=True)
args.output.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n')
print('valid',len(records),'invalid',len(invalid))
