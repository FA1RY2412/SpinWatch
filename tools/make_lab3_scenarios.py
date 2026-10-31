"""Generate product-specific Wokwi CLI scenarios. Generation is not a run."""
from pathlib import Path
import json
import random

root=Path(__file__).resolve().parents[1]/'tools/scenarios'
root.mkdir(parents=True,exist_ok=True)
def serial(text):return {'write-serial':text+'\n'}
def delay(ms):return {'delay':str(ms)+'ms'}
def control(part,name,value):return {'set-control':{'part-id':part,'name':name,'value':value}}
def save(name,steps):
    target=root/(name+'.yaml')
    # JSON is a YAML 1.2 subset and keeps newline command bytes unambiguous.
    target.write_text(json.dumps({'name':'SpinWatch '+name,'version':1,'author':'SpinWatch',
                                  'steps':steps},ensure_ascii=False,indent=2)+'\n')
def boot():return [{'wait-serial':'raw_sd=1'},serial('stats reset')]
def finish():return [serial('stats'),{'wait-serial':'LOAD t_us='},delay(150),serial('store'),delay(100)]
save('S1-idle-60s',boot()+[delay(60000)]+finish())
nominal=boot()+[control('imu','rotationZ',0),serial('start'),{'wait-serial':'value=observing'}]
for minute in range(60):
    nominal += [control('imu','rotationZ',100 if minute%2==0 else -150),delay(120),
                control('imu','rotationZ',0),delay(59880)]
    if minute%10==9:nominal += [serial('status')]
save('S2-nominal-hour',nominal+[delay(1100)]+finish()+[serial('journal'),delay(1000)])
worst=boot()+[control('imu','rotationZ',0),serial('start'),{'wait-serial':'value=observing'}]
for episode in range(70):
    worst += [control('imu','rotationZ',100 if episode%2 else -150),delay(60),
              control('imu','rotationZ',0),delay(100)]
rng=random.Random(20261028)
for event in range(30):
    worst += [serial('export'),delay(rng.randrange(1,70)),control('button','pressed',1),
              serial('status'),delay(70),control('button','pressed',0),delay(1400)]
save('S3-export-30-buttons',worst+finish())
boundary=boot()
for n in [1,2,4,8,16,32,64,128]:
    boundary += [serial('stats reset'),serial('status\n'*(n-1)+'status'),delay(3000),
                 serial('stats'),{'wait-serial':'LOAD t_us='},delay(500)]
save('UART-boundary',boundary)
save('recovery-after-restart',[{'wait-serial':'raw_sd=1'},serial('store'),serial('journal'),delay(2000)])
print('Prepared',len(list(root.glob('*.yaml'))),'scenarios; none executed')
