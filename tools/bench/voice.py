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
A=[];C=[];E=[];R=[];X=[]
for s in people:
    u=sorted(glob.glob(f'{root}/{s}/*/*.flac'));U=[]
    for f in u:
        x,r=sf.read(f)
        if 5<=len(x)/r<=9: U.append((f,x,r))
    if len(U)<9: print('건너뜀',s);continue
    ref=U[0];sf.write('ref.wav',rs(game(ref[1],ref[2]),11000,24000),24000)
    p=sum(print_(game(x,r),11000) for _,x,r in U[:6]);p/=np.linalg.norm(p)
    ceil=np.mean([p@print_(game(x,r),11000) for _,x,r in U[6:9]])
    if 'avg' in which:
        V=[]
        for i,(f,x,r) in enumerate(U[:6]):
            sf.write(f'r{i}.wav',rs(game(x,r),11000,24000),24000)
            run(['./qwen-codec','--model','codec.gguf','--talker','talker.gguf','-i',f'r{i}.wav'])
            V.append(np.fromfile(f'r{i}.spk','<f4'))
        np.mean(V,0).astype('<f4').tofile('avg.spk');os.replace('r0.rvq','ref.rvq')
    got=[]
    for i,t in enumerate(T):
        best=[]
        for seed in ((1,2,3) if i==0 else (1,)):
            t0=time.time();r=speak('ref.wav',t,seed,'o.wav',txt[os.path.basename(ref[0])[:-5]],None);d=time.time()-t0
            if not os.path.exists('o.wav'): continue
            y,sr=sf.read('o.wav');os.remove('o.wav');y=y if y.ndim==1 else y.mean(1)
            if len(y)<sr: print('짧음',s,i);continue
            v=float(p@print_(y,sr));h=''.join(z.text for z in asr.transcribe(rs(y,sr,16000).astype(np.float32),language='ko')[0]);e=cer(t,h)
            print('OUT',which,s,sex[s],i,seed,'닮음 %.3f 발음오류 %.2f 길이 %.1f 시간 %.1f'%(v,e,len(y)/sr,d),h[:60],flush=True)
            if seed==1: A.append(v);E.append(e);R.append(d/(len(y)/sr))
            best.append(v)
            if s==people[0] and i==0 and seed==1: print('LOG',r.stderr[-1800:],flush=True)
        if i==0 and best: X.append(max(best))
    C.append(ceil);print('CEIL',s,round(float(ceil),3),flush=True)
print('SUM',which,'닮음 평균 %.3f (최저 %.3f 최고 %.3f) 3번중최고 %.3f | 진짜 본인 %.3f | 발음오류 %.3f | 0.7이상 %.0f%% | 1초당 %.1f초'%(np.mean(A),min(A),max(A),np.mean(X),np.mean(C),np.mean(E),100*np.mean(np.array(A)>=.7),np.median(R)))
