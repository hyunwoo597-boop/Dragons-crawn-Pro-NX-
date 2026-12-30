# 외국인 억양과 밋밋함을 줄이는 방법 견주기. 공개 음성만 쓴다: LibriSpeech(CC BY 4.0), FLEURS 한국어(CC BY 4.0)
import csv,random,torch,pyworld
from common import *
who=int(sys.argv[1]);stage=sys.argv[2]
if stage=="gen":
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
if stage=='measure':
    p=np.load('p.npy')
    for l in open('list.tsv'):
        n,s,i,seed,f=l.rstrip('\n').split('\t')
        if not os.path.isfile(f): continue
        y,r=sf.read(f)
        if y.ndim>1: y=y[:,0]
        try:
            m=measure(y,r,T[int(i)]);m['sim']=float(p@print_(y,r)) if len(y)>r*1.2 else float('nan')
            print('ROW\t%s\t%s\t%s\t%s\t'%(n,s,i,seed)+'\t'.join('%s=%.3f'%z for z in m.items()),flush=True)
        except Exception as x: print('ERR',n,x,flush=True)
    sys.exit()
root='LibriSpeech/dev-clean';sex={l.split('|')[0].strip():l.split('|')[1].strip() for l in open('LibriSpeech/SPEAKERS.TXT') if l[0]!=';'};txt={}
for f in glob.glob(root+'/*/*/*.txt'):
    for l in open(f): k,t=l.rstrip().split(' ',1); txt[k]=t.capitalize()
G={}
for s in sorted(os.listdir(root)): G.setdefault(sex[s],[]).append(s)
s=(G['M'][:4]+G['F'][:2])[who]
def utt(s,n):
    U=[]
    for f in sorted(glob.glob(f'{root}/{s}/*/*.flac')):
        x,r=sf.read(f)
        if 5<=len(x)/r<=9: U.append((os.path.basename(f)[:-5],game(x,r)))
        if len(U)==n: break
    return U
def vec(g): sf.write('r.wav',rs(g,11000,24000),24000);return vox('r.wav',True)[0]
U=utt(s,10);p=sum(print_(g,11000) for _,g in U[:6]);p/=np.linalg.norm(p);np.save('p.npy',p)
e=np.mean([vec(g) for _,g in U[:6]],0)
mean=np.mean([vec(utt(o,1)[0][1]) for o in G['M'][5:15]+G['F'][5:15]],0)
print('OUT 음색 벡터 크기 %.2f, 평균과 거리 %.2f'%(np.linalg.norm(e),np.linalg.norm(e-mean)),flush=True)
j=np.concatenate(sum([[trim(g,11000),np.zeros(2750)] for _,g in U[:3]],[])[:-1]+[np.zeros(5500)]);sf.write('ref.wav',rs(j,11000,24000),24000)
sf.write('all.wav',rs(np.concatenate([trim(g,11000) for _,g in U]),11000,16000),16000)
en=vox('ref.wav')[1];ent=' '.join(txt[k]+'.' for k,_ in U[:3])+' '
os.makedirs('w',exist_ok=True);L=open('list.tsv','w')
def boot(e,c,said,n):   # 한국어로 말한 견본을 문장마다 여러 개 만들어 가장 나은 것을 잇는다
    O=[]
    for q,t in enumerate(REFS):
        B=[]
        for k in range(n):
            y=speak(e,c,said,t,100+k)
            if y is None: continue
            m=measure(y,24000,t);v=float(p@print_(y,24000));B.append((v+.08*max(-3,m['pron'])+.1*m['lp'],v,m,y))
        b=max(B,key=lambda z:z[0]);print('OUT 견본',s,q,'닮음 %.2f'%b[1],{k:round(float(v),2) for k,v in b[2].items()},flush=True)
        O+=[trim(b[3],24000),np.zeros(6000)]
    sf.write('b.wav',np.concatenate(O),24000);return vox('b.wav')[1]
RT=' '.join(REFS)+' '
bd=boot(e,en,ent,5);amp=lambda k:mean+k*(e-mean)
V={'B 음색만':(e,None,''),'B1.5 음색만 강조':(amp(1.5),None,''),'B2 음색만 강조':(amp(2),None,''),
   'H 한국어 견본 셋':(e,bd,RT),'H1.5 견본 셋+강조':(amp(1.5),bd,RT),'H2 견본 셋+강조':(amp(2),bd,RT)}
for z,(n,(a,c,said)) in enumerate(V.items()):
    for i,t in enumerate(T):
        for seed in range(2):
            y=speak(a,c,said,t,seed)
            if y is None: continue
            f=f'w/{z}_{i}_{seed}.wav';sf.write(f,trim(y,24000),24000);L.write('\t'.join(map(str,[n,s,i,seed,f]))+'\n')
L.close();json.dump(T,open('T.json','w'))
# 감정: 대사의 원본에서 뽑은 음색 벡터가 말투를 옮겨 오는지 (CREMA-D, ODbL)
def f0(y,r):
    f,_=pyworld.harvest(low(y,r).astype(np.float64),16000,60,600);f=f[f>0]
    return (12*np.log2(np.median(f)/100),float(np.std(12*np.log2(f/np.median(f))))) if len(f)>10 else (np.nan,np.nan)
A=1001+who*2;C={}
for k in ['IEO_NEU_XX','DFA_NEU_XX','ITH_NEU_XX','IEO_ANG_HI','IEO_SAD_HI','IEO_FEA_HI','IEO_HAP_HI']:
    f=f'crema_{k}.wav';subprocess.run(['curl','-fsSL','--retry','3','-o',f,f'https://media.githubusercontent.com/media/CheyneyComputerScience/CREMA-D/master/AudioWAV/{A}_{k}.wav'])
    if os.path.isfile(f): y,r=sf.read(f);y=trim(y,r);C[k]=(y,r,vec(game(y,r)))
N=[v[2] for k,v in C.items() if 'NEU' in k]
if N:
    n=np.mean(N,0)
    for k,(y,r,v) in C.items():
        if 'NEU' in k and 'IEO' not in k: continue
        for nm,q in (('평균',n),('대사',v),('반반',(n+v)/2),('강조',n+1.5*(v-n))):
            for i in (1,2):
                o=speak(q,None,'',T[i],1)
                if o is not None: m=measure(o,24000,T[i]);print('EMO\t%d\t%s\t%s\t%d\t%.1f\t%.1f\t%.1f\t%.1f\t%.2f\t%.1f'%((A,k,nm,i)+f0(y,r)+f0(o,24000)+(m['pron'],m['rate'])),flush=True)
