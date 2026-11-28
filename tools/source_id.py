from pathlib import Path
import hashlib
root=Path(__file__).resolve().parents[1]
files=[p for p in (root/'firmware').rglob('*') if p.is_file() and 'build' not in p.parts and (p.suffix in {'.c','.h','.s','.ld','.ioc'} or p.name=='Makefile')]
files += [root/'diagram.json',Path(__file__).resolve()]
h=hashlib.sha256()
for p in sorted(files):
    h.update(str(p.relative_to(root)).encode()+b'\0'+p.read_bytes()+b'\0')
print(h.hexdigest())
