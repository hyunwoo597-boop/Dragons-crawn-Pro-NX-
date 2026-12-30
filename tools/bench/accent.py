# 외국인 억양과 밋밋함을 줄이는 방법 견주기. 공개 음성만 쓴다: LibriSpeech(CC BY 4.0), FLEURS 한국어(CC BY 4.0)
import csv,random,torch,pyworld
from common import *
who=int(sys.argv[1])
P=subprocess.Popen(['java','-Dfile.encoding=UTF-8','-Dstdout.encoding=UTF-8','-cp','o','HqTool',os.path.abspath('h/libvchq.so'),'t.gguf','c.gguf'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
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
   "어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다.","멈춰라! 거기 누구냐? 이곳은 아무나 들어올 수 있는 곳이 아니다!","안 돼, 제발... 날 두고 가지 마!"]
REF="아주 먼 옛날, 사막 한가운데에 커다란 왕국이 있었지. 그런데 어느 날 밤, 아무도 모르게 성문이 열렸어! 대체 누가, 왜 그런 짓을 했을까?"
F=[r for r in csv.reader(open('fleurs.tsv'),delimiter='\t',quoting=csv.QUOTE_NONE) if len(r)>3]
if who==0:   # 기준: 진짜 한국 사람
    M=[measure(*sf.read('dev/'+r[1]),r[2]) for r in F[:25] if not re.search('[0-9A-Za-z]',r[2])]
    print('OUT 진짜 한국인',{k:round(float(np.mean([m[k] for m in M])),2) for k in M[0]},len(M),flush=True)
root='LibriSpeech/dev-clean';sex={l.split('|')[0].strip():l.split('|')[1].strip() for l in open('LibriSpeech/SPEAKERS.TXT') if l[0]!=';'};txt={}
for f in glob.glob(root+'/*/*/*.txt'):
    for l in open(f): k,t=l.rstrip().split(' ',1); txt[k]=t.capitalize()
G={}
for s in sorted(os.listdir(root)): G.setdefault(sex[s],[]).append(s)
s=(G['M'][:4]+G['F'][:2])[who];U=[]
for f in sorted(glob.glob(f'{root}/{s}/*/*.flac')):
    x,r=sf.read(f)
    if 5<=len(x)/r<=9: U.append((os.path.basename(f)[:-5],game(x,r)))
p=sum(print_(g,11000) for _,g in U[:6]);p/=np.linalg.norm(p)
E=[]
for _,g in U[:6]: sf.write('r.wav',rs(g,11000,24000),24000);E.append(vox('r.wav',True)[0])
e=np.mean(E,0)
j=np.concatenate(sum([[trim(g,11000),np.zeros(2750)] for _,g in U[:3]],[])[:-1]+[np.zeros(5500)]);sf.write('r.wav',rs(j,11000,24000),24000)
en=vox('r.wav')[1];ent=' '.join(txt[k]+'.' for k,_ in U[:3])+' '
j=np.concatenate([trim(U[0][1],11000),np.zeros(2750)]);sf.write('r.wav',rs(j,11000,24000),24000);en1=vox('r.wav')[1];en1t=txt[U[0][0]]+'. '
def boot(c,said,n=8):   # 한국어로 말한 견본을 여러 개 만들어 고른다
    B=[]
    for k in range(n):
        y=speak(e,c,said,REF,100+k)
        if y is None: continue
        m=measure(y,24000,REF);v=float(p@print_(y,24000));B.append((v+.08*m['pron']+.1*m['lp'],v,m,y))
    b=max(B,key=lambda z:z[0]);print('OUT 견본',s,'닮음 %.2f'%b[1],{k:round(v,2) for k,v in b[2].items()},'후보',' '.join('%.2f/%.1f'%(z[1],z[2]['pron']) for z in B),flush=True)
    y=np.concatenate([trim(b[3],24000),np.zeros(6000)]);sf.write('b.wav',y,24000);return vox('b.wav')
bx,bc=boot(None,'');_,bd=boot(en,ent)
nat=next(r for r in F if r[-1].strip().upper().startswith('F' if sex[s]=='F' else 'MALE'[:1]) and not re.search('[0-9A-Za-z]',r[2]) and 6<sf.info('dev/'+r[1]).duration<12)
y,r=sf.read('dev/'+nat[1]);sf.write('r.wav',rs(np.concatenate([trim(y,r),np.zeros(r//4)]),r,24000),24000);nc=vox('r.wav')[1]
V={'A 지금(영어 20초)':(e,en,ent),'B 음색만':(e,None,''),'C 한국어 견본(음색만에서)':(e,bc,REF+' '),'D 한국어 견본(영어에서)':(e,bd,REF+' '),
   'E 영어 7초+견본C':(e,np.concatenate([en1,bc],1),en1t+REF+' '),'F 영어 7초+견본D':(e,np.concatenate([en1,bd],1),en1t+REF+' '),'G 진짜 한국인 소리':(e,nc,nat[2]+' ')}
for n,(a,c,said) in V.items():
    for i,t in enumerate(T):
        for seed in range(3):
            y=speak(a,c,said,t,seed)
            if y is None: continue
            m=measure(y,24000,t);m['sim']=float(p@print_(y,24000)) if len(y)>30000 else float('nan')
            print('ROW\t%s\t%s\t%d\t%d\t'%(n,s,i,seed)+'\t'.join('%s=%.3f'%z for z in m.items()),flush=True)
