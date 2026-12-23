import sys,json,glob,re
sys.stdout.reconfigure(encoding='utf-8')
w=sys.argv[1]; r=[x for x in map(json.loads,open(w+'/journal.jsonl',encoding='utf-8')) if x.get('type')=='result']
for x in r[:-1]:
    for f in x['result']['findings']: print(f"[{f['severity']}] {f['file'].split('/')[-1]}:{f['line']} {f['problem'][:170]}")
print('=== FIX REPORT'); print(r[-1]['result'])
print('=== commands that could break the rules')
for p in glob.glob(w+'/agent-*.jsonl'):
    for l in open(p,encoding='utf-8'):
        try: c=(json.loads(l).get('message') or {}).get('content')
        except ValueError: continue
        for b in c if isinstance(c,list) else []:
            if b.get('type')=='tool_use':
                t=str(b['input'].get('command') or '')
                if re.search(r'unit\.exe|asio_test_host|ctest|ISCC|probe/|regsvr|\.exe',t): print('-',p[-12:-6],t[:260].replace('\n',' ; '))
