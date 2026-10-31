import matplotlib.pyplot as plt
from pathlib import Path
p=Path('docs/captures/lab3/final/s3-actual.vcd');t=0; ev={'!':[],'"':[],'$':[]};state={k:0 for k in ev};lo=209.36;hi=210.0
for line in p.open():
 if line.startswith('#'):t=int(line[1:])/1e9
 elif len(line.strip())==2 and line.strip()[1] in ev:
  val=int(line[0]); k=line[1]
  if t<lo:state[k]=val
  elif t<=hi:ev[k].append((t,val))
fig,ax=plt.subplots(figsize=(10,3.4)); colors=['#245b8a','#a33f31','#42764b']
for i,(k,label) in enumerate([('!','PA1 — вхід'),('"','PA7 — підтвердження'),('$','PA10 — крок експорту')]):
 points=[(lo,state[k])]+ev[k]+[(hi,ev[k][-1][1] if ev[k] else state[k])];ax.step([(x-lo)*1000 for x,y in points],[2-i+y*.55 for x,y in points],where='post',label=label,color=colors[i],linewidth=1.2)
x=(209.5-lo)*1000;y=(209.530492775-lo)*1000
ax.axvline(x,color='#245b8a',linestyle='--',alpha=.7);ax.axvline(y,color='#a33f31',linestyle='--',alpha=.7);ax.annotate('30,492775 мс',((x+y)/2,2.8),ha='center',fontsize=10);ax.annotate('',(x,2.68),(y,2.68),arrowprops={'arrowstyle':'<->'});ax.set_ylim(-0.15,3.05);ax.set_yticks([]);ax.set_xlabel('Час від 209,360 с модельного VCD, мс');ax.set_title('S3: вхід усередині логічної серії експорту 64 епізодів');ax.legend(loc='upper right',fontsize=8);ax.grid(axis='x',alpha=.25);fig.tight_layout();fig.savefig('docs/figures/s3-vcd-fragment.png',dpi=180)
