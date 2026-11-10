from pathlib import Path
import re
root = Path(__file__).resolve().parents[1]
allowed = {'watch.h','gyro_z.h','i2c_session.h','episode_log.h','sector_io.h','sd_spi.h','stdint.h','stdbool.h','stddef.h','string.h','limits.h'}
for folder in ['App','Devices']:
    for path in (root/'firmware'/folder).glob('*.[ch]'):
        text=path.read_text()
        assert set(re.findall(r'#include\s*[<"]([^>"]+)',text)) <= allowed, path
        assert not re.search(r'\bHAL_|\bGPIO[A-F]\b|stm32c0xx',text), path
assert not (root/'firmware/Platform/profile.h').exists()
print('App/Devices dependency boundaries passed')
