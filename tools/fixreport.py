import sys,json,glob,os
sys.stdout.reconfigure(encoding='utf-8')
w=sys.argv[1]; r=[json.loads(l) for l in open(w+'/journal.jsonl',encoding='utf-8')]
last=[x for x in r if x.get('type')=='result'][-1]
print(last['agentId']); print(last['result'])
print('=== commands the fix agent ran')
for l in open(f"{w}/agent-{last['agentId']}.jsonl",encoding='utf-8'):
    try: c=(json.loads(l).get('message') or {}).get('content')
    except ValueError: continue
    if isinstance(c,list):
        for b in c:
            if b.get('type')=='tool_use':
                i=b['input']; print('-',b['name'],'|',str(i.get('command') or i.get('file_path') or '')[:450].replace('\n',' ; '))
