import json,urllib.request,subprocess,os,time
R=json.load(urllib.request.urlopen('https://firefox.settings.services.mozilla.com/v1/buckets/main/collections/translations-models/records'))['data']
b=json.load(urllib.request.urlopen('https://firefox.settings.services.mozilla.com/v1/'))['capabilities']['attachments']['base_url']
K=[r for r in R if (r.get('fromLang') or r.get('sourceLanguage'))=='en' and (r.get('toLang') or r.get('targetLanguage'))=='ko']
for r in K: print('REC',r['name'],r['version'],r.get('architecture'),r['attachment']['size'],r['attachment']['location'],r['attachment']['hash'],r.get('filter_expression'))
v=sorted({r['version'] for r in K},key=lambda s:[int(x) if x.isdigit() else 0 for x in s.replace('a','.').split('.')])[-1]
os.makedirs('fx',exist_ok=True)
f={}
for r in K:
    if r['version']!=v: continue
    n=r['name']; p='fx/'+n; subprocess.run(['curl','-fsSL','-o',p,b+r['attachment']['location']],check=True)
    if r['attachment']['location'].endswith('.zst') or open(p,'rb').read(4)==b'\x28\xb5\x2f\xfd': subprocess.run(['zstd','-dqf',p,'-o',p+'.d'],check=True); os.replace(p+'.d',p)
    f[r['fileType']]=os.path.abspath(p)
print('FILES',f)
vs=[f['vocab']]*2 if 'vocab' in f else [f['srcvocab'],f['trgvocab']]
c=f"""models: ['{f['model']}']
vocabs: ['{vs[0]}','{vs[1]}']
beam-size: 1
normalize: 1.0
word-penalty: 0
max-length-break: 128
mini-batch-words: 1024
workspace: 128
max-length-factor: 2.0
skip-cost: true
quiet: true
quiet-translation: true
gemm-precision: int8shiftAlphaAll
"""
if 'lex' in f: c+=f"shortlist: ['{f['lex']}', false]\n"
open('fx/c.yml','w').write(c)
import bergamot
s=bergamot.Service(bergamot.ServiceConfig(numWorkers=1)); m=s.modelFromConfigPath('fx/c.yml')
L=[l.strip() for l in open('tools/bench/lines.txt') if l.strip()]
t=time.time()
o=s.translate(m,bergamot.VectorString(L),bergamot.ResponseOptions())
for a,r in zip(L,o): print('OUT firefox |',a,'|',r.target.text)
print('TIME firefox',(time.time()-t)/len(L))
