# Writes a plan of hard-linked images for the probe build: plan.py SRC WORK SESSION KIND ARMS RUNS GAP_MS [KEYS]
import json, os, random, sys
src, work, session, kind, arms, runs, gap = sys.argv[1:8]
arms=arms.split(','); runs=int(runs); gap=int(gap)
keys=(sys.argv[8] if len(sys.argv)>8 else '24mp.jpg,24mp.png,64mp.jpg,64mp.png').split(',')
random.seed(session); folder=os.path.abspath(os.path.join(work,session)); os.makedirs(folder)
steps=[]; n=0
def link(key,sub='photos'):
    global n; n+=1; d=os.path.join(folder,sub); os.makedirs(d,exist_ok=True)
    p=os.path.join(d,f'{n:03}-{key}'); os.link(os.path.join(src,key),p); return p.replace('\\','/')
def spacer(): steps.append(dict(kind='photo',arm='off',label='spacer',path=link('2mp.jpg'),gapMs=gap))
if kind=='photo':
    first=link('2mp.jpg')
    for r in range(runs):
        cells=[(k,a) for k in keys for a in arms]; random.shuffle(cells)
        for k,a in cells:
            spacer(); steps.append(dict(kind='photo',arm=a,label=k,path=link(k),gapMs=gap))
    spacer()
else:
    first=link('2mp.jpg')
    files={k:[link(k,'thumbs') for _ in range(12)] for k in keys}
    edge=256
    for r in range(runs):
        cells=[(k,a) for k in keys for a in arms]; random.shuffle(cells)
        for k,a in cells:
            edge-=1; steps.append(dict(kind='thumbs',arm=a,label='12x'+k,paths=files[k],edge=edge,gapMs=gap))
json.dump(dict(first=first,grid=kind!='photo',steps=steps),open(os.path.join(folder,'plan.json'),'w'))
print(folder,len(steps),'steps')
