# CosyVoice 3를 감정 시험에 견준다. emo.py와 같은 글, 같은 잣대. 인자: ko(한국 여성 견본) 또는 ja(일본 여성 견본). 견본은 FLEURS(CC BY 4.0)
import sys,os,subprocess,base64,re,csv,glob,time
import numpy as np, soundfile as sf
src=open('tools/bench/emo.py',encoding='utf-8').read();who=sys.argv[1];M='cosyvoice3-Q8_0-'+who
exec('import torch,pyworld\nfrom common import rs,emb,trim\n'+src[src.index('from transformers'):src.index("V='30대")])
H='https://huggingface.co/datasets/google/fleurs/resolve/main/data/'
def clips(l,part):
    subprocess.run(f'mkdir -p {l}{part}; curl -fsSL --retry 3 {H}{l}/audio/{part}.tar.gz | tar xz -C {l}{part}; curl -fsSL --retry 3 -o {l}{part}.tsv {H}{l}/{part}.tsv',shell=True,check=True);o=[]
    for r in csv.reader(open(f'{l}{part}.tsv',encoding='utf-8'),delimiter='\t',quoting=csv.QUOTE_NONE):
        f=glob.glob(f'{l}{part}/**/{r[1]}',recursive=True)
        if f and r[-1].strip().upper()=='FEMALE': x,q=sf.read(f[0]);o.append((trim(x,q),q,r[1],r[2]))
    return o
def clean(c):   # 말소리와 바탕 잡음의 차이(dB). 클수록 깨끗한 녹음
    x=c[0];n=c[1]//50;e=np.sort([np.sqrt(np.mean(x[i:i+n]**2))+1e-6 for i in range(0,len(x)-n,n)]);return 20*np.log10(e[int(len(e)*.9)]/e[int(len(e)*.05)])
if who=='ko': c=[c for c in clips('ko_kr','dev') if c[2]=='14474626712370288502.wav'][0]
else: c=max([c for c in clips('ja_jp','dev')+clips('ja_jp','test') if 6<=len(c[0])/c[1]<=10],key=clean)
print('OUT 견본',who,c[2],'%.1f초 깨끗함 %.0fdB'%(len(c[0])/c[1],clean(c)),flush=True)
sf.write('ref.wav',rs(c[0],c[1],24000),24000);me=emb(rs(c[0],c[1],16000).astype(np.float32))
CLI=glob.glob('cb/**/cosyvoice-cli',recursive=True)[0];base=[CLI,'--model','cv.gguf','--threads','4']
def run(a):
    r=subprocess.run(a,capture_output=True,text=True,errors='replace')
    if r.returncode: print('OUT 실패',r.returncode,(r.stdout+r.stderr)[:900],flush=True)
    return r.returncode==0
assert run([CLI,'--frontend-only','--speech-tokenizer','st.onnx','--campplus','cp.onnx','--prompt-audio','ref.wav','--prompt-text',c[3],'--prompt-speech-output','ref.gguf'])
def say(ins,t,seed):
    if os.path.exists('q.wav'): os.remove('q.wav')
    b=time.time();ok=run(base+['--prompt-speech','ref.gguf','--text',t,'--output','q.wav','--seed',str(seed)]+(['--mode','instruct','--instruction',ins] if ins else ['--mode','cross-lingual']))
    return (sf.read('q.wav')[0],time.time()-b) if ok and os.path.exists('q.wav') else (None,0)
ZH={'담담':'请用温柔的讲故事的语气说。','슬픔':'请非常伤心地说一句话。','분노':'请非常生气地说一句话。','기쁨':'请非常开心地说一句话。','긴장':'请用非常害怕的、低声耳语的语气说。'}
C={'지시 없음':lambda k:'','감정별(영)':lambda k:EN[k],'감정별(중)':lambda k:ZH[k],'감정별(한)':lambda k:KO[k]}
s=src[src.index('for n,f in C.items():'):src.index('p.stdin.close()')]
s=s.replace('es.append(emb(x))','es.append(emb(x));like.append(float(es[-1]@me))').replace("    Z=[];es=[];J=[]","    Z=[];es=[];J=[];like=[]").replace("같은 목소리 %.2f 배속 %.1f'%(","같은 목소리 %.2f 배속 %.1f 견본과 닮음 %.2f'%(").replace("q[5]/q[4])","q[5]/q[4],np.mean(like))")
assert s.count('like')==4,s.count('like')
exec(s)
