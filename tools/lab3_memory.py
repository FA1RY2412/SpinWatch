"""Extract current ELF/map/.su facts inside the ARM build container."""
from pathlib import Path
import argparse
import collections
import hashlib
import json
import re
import subprocess

root=Path(__file__).resolve().parents[1];build=root/'firmware/build'
parser=argparse.ArgumentParser();parser.add_argument('--output',type=Path,required=True);args=parser.parse_args()
if args.output.exists():raise SystemExit('Use a new memory report path')
elf=build/'firmware.elf'
sections={}
for line in subprocess.check_output(['arm-none-eabi-size','-A',str(elf)],text=True).splitlines():
    match=re.fullmatch(r'(\.[\w.]+)\s+(\d+)\s+(\d+)',line.strip())
    if match:sections[match[1]]={'bytes':int(match[2]),'address':int(match[3])}
modules=collections.defaultdict(lambda:collections.defaultdict(int))
linked=(build/'firmware.map').read_text().split('Linker script and memory map',1)[1].split('OUTPUT(',1)[0]
pattern=r'^ (\.(?:text|rodata|data|bss|isr_vector|ARM)[\w.]*)\s*\n?\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+([^\n]+\.o\)?)\s*$'
for section,address,size,obj in re.findall(pattern,linked,re.M):
    if not 0x08000000<=int(address,16)<0x08008000 and not 0x20000000<=int(address,16)<0x20003000:continue
    modules[obj][section.split('.')[1]]+=int(size,16)
stack=[]
for path in build.glob('*.su'):
    for line in path.read_text().splitlines():
        location,bytes_,kind=line.split('\t')
        stack.append({'location':location,'frame':int(bytes_),'kind':kind})
symbols=[]
for line in subprocess.check_output(['arm-none-eabi-nm','-S','--size-sort','--radix=d',str(elf)],text=True).splitlines():
    parts=line.split()
    if len(parts)==4 and parts[2] in 'bBdD':symbols.append({'symbol':parts[3],'bytes':int(parts[1]),'kind':parts[2]})
static_ram=sections['.data']['bytes']+sections['.bss']['bytes']
report={'elf_sha256':hashlib.sha256(elf.read_bytes()).hexdigest(),'sections':sections,
        'static_ram_bytes':static_ram,'reserved_heap_bytes':512,'painted_stack_bytes':2048,
        'ram_after_link_reserves_bytes':12288-static_ram-512-2048,
        'heap_max_before_reserved_stack_bytes':12288-static_ram-2048,
        'modules_input_upper_estimates':dict(modules),
        'module_limits':'Input contributions in GNU map can overlap after string merging/relaxation. Do not sum these as exact final flash. Final section totals and named RAM symbols are authoritative.',
        'largest_ram_symbols':symbols[-15:],
        'largest_compiled_frames':sorted(stack,key=lambda r:r['frame'],reverse=True)[:20],
        'stack_limits':['GCC .su gives individual frames, not complete call depth.',
                        'Prebuilt newlib/libgcc and indirect callback paths are not fully bounded by .su.',
                        'Runtime stack painting and heap peak require an actual MCU/Wokwi run.'],
        'runtime_stack_used_bytes':None,'runtime_heap_peak_bytes':None}
args.output.parent.mkdir(parents=True,exist_ok=True)
args.output.write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n')
print('static RAM',static_ram,'reserve remainder',report['ram_after_link_reserves_bytes'])
