# 외국인 억양과 밋밋함을 줄이는 방법 견주기. 공개 음성만 쓴다: LibriSpeech(CC BY 4.0), FLEURS 한국어(CC BY 4.0)
import csv,random,torch,pyworld
from common import *
who=int(sys.argv[1]);stage="gen"
P=None if stage!='gen' else subprocess.Popen(['java','-Dfile.encoding=UTF-8','-Dstdout.encoding=UTF-8','-cp','o','HqTool',os.path.abspath('h/libvchq.so'),'t.gguf','c.gguf'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
def cmd(*c):
    P.stdin.write('\t'.join(map(str,c))+'\n');P.stdin.flush();r=P.stdout.readline().strip()
    if r!='ok': print('ERR',c[0],r,flush=True)
    return r=='ok'
def vox(wav,only=False):
    cmd('X',wav,'v.bin',int(only));v=np.fromfile('v.bin','<i4');d,k,t=v[:3];return v[3:3+d].view('<f4').copy(),v[3+d:].reshape(k,t) if k else None
def speak(e,c,said,text,seed):
    k,t=c.shape if c is not None else (0,0)
    np.concatenate([np.array([len(e),k,t],'<i4'),e.astype('<f4').view('<i4'),c.reshape(-1) if c is not None else np.zeros(0,'<i4')]).astype('<i4').tofile('s.bin')
    n=sum(x.isalnum() for x in text)
    if not cmd('S','s.bin',said,text,seed,min(375,30+5*n),'o.wav'): return None
    y,r=sf.read('o.wav');return y if len(y)>12000 else None
from transformers import Wav2Vec2ForCTC,Wav2Vec2Processor
KO='kresnik/wav2vec2-large-xlsr-korean';pr=Wav2Vec2Processor.from_pretrained(KO);ko=Wav2Vec2ForCTC.from_pretrained(KO).eval()
mosm=torch.hub.load('tarepan/SpeechMOS:v1.2.0','utmos22_strong',trust_repo=True).eval()
from faster_whisper import WhisperModel
asr=WhisperModel('small',device='cpu',compute_type='int8')
def low(y,r): return rs(rs(y,r,11000),11000,16000).astype(np.float32)   # 모두 게임 대역으로 맞춰 잰다
def measure(y,r,text):
    x=trim(low(y,r),16000);x=x/np.abs(x).max()*.8
    with torch.no_grad():
        l=torch.log_softmax(ko(pr(x,sampling_rate=16000,return_tensors='pt').input_values).logits,-1)
        t=[i for i in pr.tokenizer(re.sub(r'[^가-힣 ]','',text)).input_ids if i!=pr.tokenizer.unk_token_id]
        g=-torch.nn.functional.ctc_loss(l.transpose(0,1),torch.tensor([t]),torch.tensor([l.shape[1]]),torch.tensor([len(t)]),blank=pr.tokenizer.pad_token_id,reduction='sum').item()/len(t)
        m=mosm(torch.from_numpy(x.copy())[None],16000).item()
    f,_=pyworld.harvest(x.astype(np.float64),16000,60,500);f=f[f>0];st=12*np.log2(f/np.median(f)) if len(f)>20 else np.zeros(1);st=st[np.abs(st)<14]
    seg,_=asr.transcribe(x,language='ko',beam_size=1);seg=list(seg);lp=np.mean([z.avg_logprob for z in seg]) if seg else -3
    return dict(pron=g,mos=m,pitch=float(np.std(st)),lp=lp,rate=len(re.sub('[^가-힣]','',text))/(len(x)/16000))
T=["그의 아름다움은 맑은 하늘에 떠오르는 달과 같았다. 그런데 술탄이 외국 땅에서 싸우겠다고 왕국을 떠났지.",
   "어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다.","멈춰라! 거기 누구냐? 이곳은 아무나 들어올 수 있는 곳이 아니다!"]
REFS=["아주 먼 옛날, 사막 한가운데에 커다란 왕국이 있었지. 그런데 어느 날 밤, 아무도 모르게 성문이 열렸어!",
      "대체 누가, 왜 그런 짓을 했을까? 아무리 물어봐도 대답하는 사람은 없었다.",
      "안 돼, 그쪽으로 가면 위험해! 내 말을 믿어 줘. 우리는 꼭 살아서 돌아갈 거야."]
import json

def f0(y,r):
    f,_=pyworld.harvest(low(y,r).astype(np.float64),16000,60,600);f=f[f>0]
    return (12*np.log2(np.median(f)/100),float(np.std(12*np.log2(f/np.median(f))))) if len(f)>10 else (np.nan,np.nan)
# CREMA-D(ODbL): 같은 사람이 차분하게, 화나서, 기뻐서, 무서워서, 슬퍼서 읽은 영어 대사
A=1001+who*2;C={};EN={'IEO':"It's eleven o'clock.",'DFA':"Don't forget a jacket.",'ITH':"I think I have a doctor's appointment.",'TAI':"The airplane is almost full.",'IWW':"I wonder what this is about."}
for k in ['ITH_NEU_XX','TAI_NEU_XX','IWW_NEU_XX','DFA_NEU_XX','IEO_NEU_XX','IEO_ANG_HI','IEO_SAD_HI','IEO_FEA_HI','IEO_HAP_HI']:
    f=f'crema_{k}.wav';subprocess.run(['curl','-fsSL','--retry','3','-o',f,f'https://media.githubusercontent.com/media/CheyneyComputerScience/CREMA-D/master/AudioWAV/{A}_{k}.wav'])
    if os.path.isfile(f): y,r=sf.read(f);C[k]=game(trim(y,r),r)
N=[k for k in C if 'NEU' in k]
def vec(g): sf.write('r.wav',rs(g,11000,24000),24000);return vox('r.wav',True)[0]
p=print_(np.concatenate([C[k] for k in N]),11000);e=np.mean([vec(C[k]) for k in N],0)
sf.write('r.wav',rs(np.concatenate(sum([[C[k],np.zeros(2750)] for k in N],[])+[np.zeros(2750)]),11000,24000),24000)
en=vox('r.wav')[1];ent=' '.join(EN[k[:3]] for k in N)+' '
def jd(a,b):
    a,b=jamo(a),jamo(b);p=list(range(len(b)+1))
    for i,x in enumerate(a):
        q=[i+1]
        for j,z in enumerate(b): q.append(min(q[j]+1,p[j+1]+1,p[j]+(x!=z)))
        p=q
    return p[-1]/max(1,len(a))
def jamo(s):
    o=[]
    for c in s:
        c=ord(c)-0xAC00
        if 0<=c<=11171: o+=[c//588,100+c%588//28]+([200+c%28] if c%28 else [])
    return o
O=[]   # 휴대폰에서처럼 받아쓰기만으로 고른다
for t in REFS:
    B=[]
    for k in range(3):
        y=speak(e,en,ent,t,100+k)
        if y is None: continue
        h=''.join(z.text for z in asr.transcribe(low(y,24000),language='ko',beam_size=1)[0]);v=float(p@print_(y,24000));B.append((v-jd(t,h),v,jd(t,h),y))
    b=max(B,key=lambda z:z[0]);print('OUT 견본',A,'%.2f %.2f'%b[1:3],flush=True);O+=[trim(b[3],24000),np.zeros(6000)]
sf.write('b.wav',np.concatenate(O),24000);bd=vox('b.wav')[1];RT=' '.join(REFS)+' '
def row(n,emo,q,c,said,seeds=(1,)):
    for i in (1,2):
        for sd in seeds:
            y=speak(q,c,said,T[i],sd)
            if y is None: continue
            m=measure(y,24000,T[i]);m['sim']=float(p@print_(y,24000));b=f0(C['IEO_NEU_XX'],11000)[0];o=f0(C['IEO_'+emo],11000);z=f0(y,24000)
            print('EMO2\t%s\t%s\t'%(n,emo[:3])+'\t'.join('%.3f'%x for x in (o[0]-b,o[1],z[0]-b,z[1],m['pron'],m['sim'],m['mos'],m['rate'])),flush=True)
row('H 견본',N[-1][4:],e,bd,RT,(1,2,3))
one=sf.read('b.wav')[0];sf.write('b1.wav',np.concatenate([O[0],O[1]]),24000);b1=vox('b1.wav')[1]
Q='정말 그렇게 할 거야? 어서 대답해 봐.'
for k in C:
    if 'NEU' in k: continue
    q=np.concatenate([C[k],np.zeros(2750)]);v=vec(C[k]);h=(v+e)/2;sf.write('r.wav',rs(q,11000,24000),24000);l=vox('r.wav')[1]
    row('K1 견본+영어 대사',k[4:],h,np.concatenate([bd,l],1),RT+EN['IEO']+' ')
    row('K2 영어 대사+견본',k[4:],h,np.concatenate([l,bd],1),EN['IEO']+' '+RT)
    row('K3 짧은 견본+영어 대사',k[4:],h,np.concatenate([b1,l],1),REFS[0]+' '+EN['IEO']+' ')
    y=speak(v,None,'',Q,5)
    if y is None: continue
    sf.write('r.wav',np.concatenate([trim(y,24000),np.zeros(6000)]),24000);m=vox('r.wav')[1]
    row('K4 견본+감정 견본',k[4:],h,np.concatenate([bd,m],1),RT+Q+' ')
    row('K5 짧은 견본+감정 견본',k[4:],h,np.concatenate([b1,m],1),REFS[0]+' '+Q+' ')
