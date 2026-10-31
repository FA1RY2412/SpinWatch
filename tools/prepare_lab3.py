"""Create a dedicated raw SD image without overwriting an existing run."""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import datetime

root=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser()
parser.add_argument('--image',type=Path,default=root/'local/spinwatch-episodes.img')
parser.add_argument('--manifest',type=Path)
args=parser.parse_args()
args.image.parent.mkdir(parents=True,exist_ok=True)
if not args.image.exists():
    with args.image.open('xb') as stream:
        stream.write(b'\xff'*(1024*1024))
    print('Created dedicated raw image',args.image)
else:
    print('Preserved existing image',args.image)
if args.manifest:
    if args.manifest.exists():
        raise SystemExit('Refusing to replace a run manifest')
    files=[root/'firmware/build/firmware.elf',root/'firmware/build/firmware.hex',
           root/'firmware/build/firmware.bin',root/'diagram.json',root/'wokwi.toml',args.image]
    report={
        'recorded_at':datetime.datetime.now().astimezone().isoformat(),
        'git_head':subprocess.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip(),
        'git_status':subprocess.check_output(['git','status','--porcelain'],cwd=root,text=True),
        'source_id':subprocess.check_output(['python3',str(root/'tools/source_id.py')],text=True).strip(),
        'files':{str(p.relative_to(root)) if p.is_relative_to(root) else str(p):
                 {'bytes':p.stat().st_size,'sha256':hashlib.sha256(p.read_bytes()).hexdigest()} for p in files},
        'conditions':{'MCU':'STM32C031C6','core_hz':48000000,'timer':'TIM3 1 MHz, uint32 microseconds',
                      'UART':'115200 8N1','SPI':'375 kHz init, 3 MHz normal','RTOS':False},
        'simulation_run':False,'note':'Pre-run inputs only. This manifest is not execution evidence.'}
    args.manifest.parent.mkdir(parents=True,exist_ok=True)
    args.manifest.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n')
