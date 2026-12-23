import sys,json
out=[]
for l in open(sys.argv[1],encoding='utf-8'):
    try: m=json.loads(l).get('message') or {}
    except ValueError: continue
    c=m.get('content')
    if not isinstance(c,list): continue
    for b in c:
        if b.get('type')=='text': out.append('TEXT '+b['text'][:500])
        elif b.get('type')=='tool_use': out.append('CALL '+str(b['input'].get('description') or b['input'].get('file_path'))[:160])
        elif b.get('type')=='tool_result':
            t=b.get('content'); t=t if isinstance(t,str) else ' '.join(x.get('text','') for x in t or [])
            out.append('RES  '+t[-1300:])
sys.stdout.reconfigure(encoding='utf-8'); print('\n'.join(out[-9:]))
