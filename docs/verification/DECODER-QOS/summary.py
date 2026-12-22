# Medians and spread per file and setting: summary.py LOG... [--csv FILE]
import glob, json, re, statistics as st, sys, collections, csv
args=sys.argv[1:]; out=None
if '--csv' in args: i=args.index('--csv'); out=args[i+1]; del args[i:i+2]
rows=[]; app=None
for si,name in enumerate(args,1):
    work=[]
    # The viewer and every decoder write their own file; "t" is a clock they share. (Early logs shared one file: a torn line is dropped.)
    lines=[]
    for part in [name]+glob.glob(glob.escape(name)+'.*'):
        for text in re.findall(r'\{[^{}]*\}',open(part,encoding='utf-8',errors='replace').read()):
            try: lines.append(json.loads(text))
            except ValueError: pass
    for d in sorted(lines,key=lambda d:d.get('t',0)):
        if d['type']=='app': print('app',{k:d[k] for k in('affinity','priority')})
        elif d['type'] in('photo','thumb'): work.append(d)
        else:
            w,work=work,[]
            want='thumb' if 'x' in d['label'] else 'photo'
            w=[x for x in w if x['type']==want]
            f=sum(x['fast'] for x in w); s=sum(x['slow'] for x in w)
            t=d.get('doneMs') if want=='thumb' else (d['decoded']-d['request'] if 'decoded' in d and 'request' in d else None)
            rows.append(dict(session=si,label=d['label'],arm=d['arm'],request_to_image_ms=t,open_to_frame_ms=d.get('frameMs'),
                decoder_cpu_ms=sum(x['cpuMs'] for x in w) if w else None,fast_share=f/(f+s) if f+s else None,decoders=len({x['pid'] for x in w}),
                control=w[0]['control'] if w else None,state=w[0]['state'] if w else None,foreground=bool(d.get('foreground')) and bool(d['foregroundEnd']),
                idle_s=d['idleMs']/1000,error=d.get('error') or ('apply %s'%d['applyError'] if 'applyError' in d else '') or ('%s failed'%d['failed'] if d.get('failed') else '')))
if out:
    with open(out,'w',newline='') as fh:
        w=csv.DictWriter(fh,rows[0].keys(),lineterminator='\n'); w.writeheader()
        for r in rows: w.writerow({k:(round(v,3) if isinstance(v,float) else v) for k,v in r.items()})
g=collections.defaultdict(list)
for r in rows: g[r['label'],r['arm']].append(r)
def f(v): v=[x for x in v if x is not None]; return f'{st.median(v):.0f} ({min(v):.0f}-{max(v):.0f})' if v else '-'
print('| File | Setting | Runs | Request to image, ms | Open to frame, ms | Decoder CPU, ms | On performance cores |\n| --- | --- | --- | --- | --- | --- | --- |')
for (l,a),v in sorted(g.items()):
    fs=[r['fast_share'] for r in v if r['fast_share'] is not None]
    print(f"| {l} | {a} | {sum(r['request_to_image_ms'] is not None for r in v)} | {f([r['request_to_image_ms'] for r in v])} | {f([r['open_to_frame_ms'] for r in v])} | {f([r['decoder_cpu_ms'] for r in v])} | {100*st.mean(fs) if fs else 0:.0f} % |")
print('foreground',sum(r['foreground'] for r in rows),'of',len(rows),'; idle s',round(min(r['idle_s'] for r in rows)),'-',round(max(r['idle_s'] for r in rows)),'; errors',collections.Counter((r['label'],r['arm'],r['error']) for r in rows if r['error']))
