# 공개 음성(LibriSpeech, CC BY 4.0)으로 음성 복제 모델을 견준다. 게임 음성처럼 11kHz 8비트로 낮춘 영어 음성에서 한국어를 만든다.
import sys,os,glob,subprocess,time,wave,re
import numpy as np, onnxruntime as ort, soundfile as sf
from scipy.signal import resample_poly
from math import gcd
which=sys.argv[1]
S=ort.InferenceSession('wespeaker.onnx')
def rs(x,a,b):
    if a==b: return x
    g=gcd(a,b); return resample_poly(x,b//g,a//g)
def fbank(x):
    N=512;nf=1+(len(x)-400)//160;win=(.5-.5*np.cos(2*np.pi*np.arange(400)/399))**.85
    mel=lambda f:np.log1p(f/700);l=mel(20);st=(mel(8000)-l)/81
    m=(mel(np.arange(256)*16000/N)-l)/st;fb=np.maximum(0,1-np.abs(m[None]-(np.arange(80)+1)[:,None]))
    s=np.stack([x[t*160:t*160+400] for t in range(nf)]);s=s-s.mean(1,keepdims=True)
    s=32768*np.concatenate([s[:,:1]*.03,s[:,1:]-.97*s[:,:-1]],1)*win
    f=np.log(np.maximum(1.19e-7,np.abs(np.fft.rfft(s,N,1))[:,:256]**2@fb.T))
    return (f-f.mean(0)).astype(np.float32)
def emb(x):
    v=S.run(None,{'feats':fbank(x)[None]})[0][0]; return v/np.linalg.norm(v)
def trim(x,r):
    e=np.array([np.sqrt(np.mean(x[i:i+r//50]**2)) for i in range(0,len(x)-r//50,r//50)]);k=np.where(e>max(e.max()*.03,1e-4))[0]
    return x[max(0,k[0]*(r//50)-r//20):(k[-1]+1)*(r//50)+r//20]
def print_(x,r):
    y=trim(rs(rs(x,r,11000) if r>11000 else x,min(r,11000),16000),16000);n=max(1,min(15,round(len(y)/64000)));size=min(len(y)//n,96000);s=0
    for i in range(n): s=s+emb(y[len(y)*i//n:][:size])
    return s/np.linalg.norm(s)
def game(x,r):
    y=rs(x,r,11000);y=y/np.abs(y).max()*.9;return np.round(y*127)/127
T=["그의 아름다움은 맑은 하늘에 떠오르는 달과 같았다. 그런데 술탄이 외국 땅에서 싸우겠다고 왕국을 떠났지.",
   "어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다.","멈춰라! 거기 누구냐? 이곳은 아무나 들어올 수 있는 곳이 아니다."]
root='LibriSpeech/dev-clean';sex={l.split('|')[0].strip():l.split('|')[1].strip() for l in open('LibriSpeech/SPEAKERS.TXT') if l[0]!=';'}
txt={}
for f in glob.glob(root+'/*/*/*.txt'):
    for l in open(f): k,t=l.rstrip().split(' ',1); txt[k]=t.capitalize()
spk={}
for s in sorted(os.listdir(root)): spk.setdefault(sex[s],[]).append(s)
people=spk['M'][:4]+spk['F'][:2]
from faster_whisper import WhisperModel
asr=WhisperModel('small',device='cpu',compute_type='int8')
def jamo(s):
    o=[]
    for c in s:
        c=ord(c)-0xAC00
        if 0<=c<=11171: o+=[c//588,100+c%588//28]+([200+c%28] if c%28 else [])
    return o
def cer(a,b):
    a,b=jamo(a),jamo(b);p=list(range(len(b)+1))
    for i,x in enumerate(a):
        q=[i+1]
        for j,y in enumerate(b): q.append(min(q[-1]+1,p[j+1]+1,p[j]+(x!=y)))
        p=q
    return p[-1]/max(1,len(a))
def run(c,inp=None):
    r=subprocess.run(c,input=inp,capture_output=True,text=True)
    if r.returncode: print('ERR',' '.join(c)[:200],r.stderr[-1500:],flush=True)
    return r
size=which.split('-')[1] if which.startswith('qwen') else ''
Q=['./qwen-tts','--model','talker.gguf','--codec','codec.gguf','--lang','korean']
def speak(ref,text,seed,out,rt,spks):
    open('ref.txt','w').write(rt)
    if which.startswith('vox'): return run(['./llama-tts','-m','lm.gguf','--mmproj','mm.gguf','-p',text,'--tts-speaker-file',ref,'--seed',str(seed),'-t','4','--output',out])
    c=Q+['--seed',str(seed),'-o',out]
    if 'avg' in which:
        c+=['--ref-spk','avg.spk','--ref-rvq','ref.rvq','--ref-text','ref.txt']
    elif 'xvec' in which: c+=['--ref-wav',ref]
    else: c+=['--ref-wav',ref,'--ref-text','ref.txt']
    return run(c,text)
# 설정 견주기: 파일 여러 개의 음색 평균 + 참조 길이, 끝의 쉼, 온도. 6번 만들어 앱과 같은 규칙으로 고른다.
opt=which.split('-')[3:];n_ref=3 if 'long' in opt else 2 if 'mid' in opt else 1
A=[];B=[];C=[];E=[];F=[];R=[];W={}
def enc(f,o):
    run(['./qwen-codec','--model','codec.gguf','--talker','talker.gguf','-i',f+'.wav'])
for s in people:
    U=[]
    for f in sorted(glob.glob(f'{root}/{s}/*/*.flac')):
        x,r=sf.read(f)
        if 5<=len(x)/r<=9: U.append((os.path.basename(f)[:-5],x,r))
    if len(U)<9: continue
    G=[game(x,r) for _,x,r in U]
    p=sum(print_(g,11000) for g in G[:6]);p/=np.linalg.norm(p);C.append(np.mean([p@print_(g,11000) for g in G[6:9]]))
    V=[]
    for g in G[:6]:
        sf.write('r.wav',rs(g,11000,24000),24000);enc('r',None);V.append(np.fromfile('r.spk','<f4'))
    np.mean(V,0).astype('<f4').tofile('avg.spk')
    j=[]
    for g in G[:n_ref]: j+=[trim(g,11000),np.zeros(2750)]
    j=np.concatenate(j[:-1]+([np.zeros(5500)] if 'sil' in opt else []))
    sf.write('ref.wav',rs(j,11000,24000),24000);enc('ref',None);os.path.exists('ref.rvq') or print('ERR rvq')
    open('ref.txt','w').write(('. ' if 'dot' in opt else ' ').join(txt[k] for k,_,_ in U[:n_ref])+'.')
    for i,t in enumerate(T):
        got=[]
        for seed in range(6):
            t0=time.time()
            run(Q+['--seed',str(seed),'-o','o.wav','--ref-spk','avg.spk','--ref-rvq','ref.rvq','--ref-text','ref.txt','--max-new','250']+(['--temp','0.6','--sub-temp','0.6'] if 't6' in opt else []),t);d=time.time()-t0
            if not os.path.exists('o.wav'): continue
            y,sr=sf.read('o.wav');os.remove('o.wav')
            if len(y)<sr: continue
            v=float(p@print_(y,sr));e=cer(t,''.join(z.text for z in asr.transcribe(rs(y,sr,16000).astype(np.float32),language='ko')[0]))
            got.append((v-.5*max(0,e-.1),v,e));R.append(d/(len(y)/sr))
        if not got: continue
        b=max(got);A+=[g[1] for g in got];E+=[g[2] for g in got];B.append(b[1]);F.append(b[2])
        W.setdefault(s,[]).append(b[1])
        print('OUT',which,s,sex[s],i,'고른 것 %.3f (발음오류 %.2f) 전체'%b[1:],' '.join('%.2f/%.2f'%g[1:] for g in got),flush=True)
print('SUM',which,'하나씩 평균 %.3f | 6개중 고른 것 평균 %.3f 최저 %.3f 0.7이상 %.0f%% | 본인 %.3f | 발음오류 하나씩 %.3f 고른것 %.3f | 1초당 %.1f'%(np.mean(A),np.mean(B),min(B),100*np.mean(np.array(B)>=.7),np.mean(C),np.mean(E),np.mean(F),np.median(R)),{k:round(float(np.mean(v)),2) for k,v in W.items()})
