# Chatterbox(폰용으로 줄인 판)의 발음, 닮음, 감정 재기. 공개 음성만 쓴다: FLEURS 일본어, 한국어(CC BY 4.0)
import csv,random,torch,pyworld
from common import *
who=int(sys.argv[1])
import unicodedata
class CB:
    def __init__(s,lm,co,st=0,pr=0):
        s.P=subprocess.Popen(['java','-Dfile.encoding=UTF-8','-Dstdout.encoding=UTF-8','-cp','o','CbTool',os.path.abspath('h/libvccb.so'),lm,co,'4',str(st),str(pr)],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True);s.ms=[];s.mem=0
    def cmd(s,*c):
        s.P.stdin.write('\t'.join(map(str,c))+'\n');s.P.stdin.flush();r=s.P.stdout.readline().strip()
        if not r.startswith('ok'): print('ERR',c[0],r,s.P.poll(),flush=True);return False
        if c[0]=='S': s.ms.append(int(r.split()[1]))
        s.mem=int(r.split()[2])//1024;return True
    def voice(s,x,r,f): sf.write('r.wav',rs(x,r,24000),24000);return s.cmd('V','r.wav',f)
    def style(s,v,x,r,f): sf.write('q.wav',rs(x,r,24000),24000);return s.cmd('M',v,'q.wav',f)
    def convert(s,v,x,r):
        sf.write('q.wav',rs(x,r,24000),24000);return sf.read('c.wav')[0] if s.cmd('C',v,'q.wav','c.wav') else None
    def say(s,f,t,g=.5,e=.5,seed=1):
        n=sum(x.isalnum() for x in t)
        if not s.cmd('S',f,'[ko]'+unicodedata.normalize('NFKD',t.lower()),g,e,seed,min(700,60+10*n),'o.wav'): return None
        y,r=sf.read('o.wav');return y if len(y)>9600 else None
    def close(s): s.P.stdin.close();s.P.wait()
from transformers import Wav2Vec2ForCTC,Wav2Vec2Processor
KO='kresnik/wav2vec2-large-xlsr-korean';pr=Wav2Vec2Processor.from_pretrained(KO);ko=Wav2Vec2ForCTC.from_pretrained(KO).eval()
for z in range(8):
    try: mosm=torch.hub.load('tarepan/SpeechMOS:v1.2.0','utmos22_strong',trust_repo=True,skip_validation=True).eval();break
    except Exception as x: print('다시',x);time.sleep(20+10*z)
from speechbrain.inference.classifiers import EncoderClassifier
lid=EncoderClassifier.from_hparams(source='speechbrain/lang-id-voxlingua107-ecapa',savedir='lid');LAB=lid.hparams.label_encoder;KOI=[i for i,l in LAB.ind2lab.items() if l.startswith('ko')][0];JAI=[i for i,l in LAB.ind2lab.items() if l.startswith('ja')][0]
def lang(x):   # 한국말처럼 들리는 정도(log 확률)와 일본말처럼 들리는 정도
    with torch.no_grad(): o=lid.classify_batch(torch.from_numpy(x.copy())[None])[0][0]
    return float(o[KOI]),float(o[JAI])
from faster_whisper import WhisperModel
asr=WhisperModel('small',device='cpu',compute_type='int8')
def low(y,r): return rs(y,r,16000).astype(np.float32)
def measure(y,r,text):
    x=trim(low(y,r),16000);x=x/np.abs(x).max()*.8
    with torch.no_grad():
        l=torch.log_softmax(ko(pr(x,sampling_rate=16000,return_tensors='pt').input_values).logits,-1)
        t=[i for i in pr.tokenizer(re.sub(r'[^가-힣 ]','',text)).input_ids if i!=pr.tokenizer.unk_token_id]
        g=-torch.nn.functional.ctc_loss(l.transpose(0,1),torch.tensor([t]),torch.tensor([l.shape[1]]),torch.tensor([len(t)]),blank=pr.tokenizer.pad_token_id,reduction='sum').item()/len(t)
        m=mosm(torch.from_numpy(x.copy())[None],16000).item()
    f,_=pyworld.harvest(x.astype(np.float64),16000,60,500);f=f[f>0];st=12*np.log2(f/np.median(f)) if len(f)>20 else np.zeros(1);st=st[np.abs(st)<14]
    seg,_=asr.transcribe(x,language='ko',beam_size=1);seg=list(seg);lp=np.mean([z.avg_logprob for z in seg]) if seg else -3
    k,j=lang(x)
    return dict(pron=g,ko=k,ja=j,mos=m,pitch=float(np.std(st)),lp=lp,rate=len(re.sub('[^가-힣]','',text))/(len(x)/16000))
T=["그대는 낡은 여관의 문을 열고 들어섰다. 난롯가에는 늙은 기사가 꾸벅꾸벅 졸고 있었다.","이런! 열쇠를 잃어버렸군… 이제 어쩌면 좋지?",
   "그 상자, 내가 열어 줄까?","우와, 정말 굉장하잖아! 네가 해냈어!"]
H='https://huggingface.co/datasets/google/fleurs/resolve/main/data/'
def fleurs(l,sex):
    subprocess.run(f'mkdir -p {l}; curl -fsSL --retry 3 {H}{l}/audio/dev.tar.gz | tar xz -C {l}; curl -fsSL --retry 3 -o {l}.tsv {H}{l}/dev.tsv',shell=True,check=True)
    o=[]
    for r in csv.reader(open(f'{l}.tsv',encoding='utf-8'),delimiter='\t',quoting=csv.QUOTE_NONE):
        if r[-1].strip().upper()!=sex: continue
        f=glob.glob(f'{l}/**/{r[1]}',recursive=True)
        if f: x,q=sf.read(f[0]);o.append((trim(x,q),q,r[2]))
    return o
def move(x,r):
    f,_=pyworld.harvest(rs(x,r,16000).astype(np.float64),16000,70,500);f=f[f>0];return float(np.std(12*np.log2(f/np.median(f)))) if len(f)>50 else 0
J=[c for c in fleurs('ja_jp','FEMALE') if 5<=len(c[0])/c[1]<=11][:120];E=np.stack([emb(rs(c[0],c[1],16000)) for c in J])
used=set();groups=[]
for i in range(len(J)):
    if i in used: continue
    g=[k for k in np.argsort(-E@E[i]) if E[k]@E[i]>.62 and k not in used]
    if len(g)>=6: groups.append(g[:8]);used|=set(g)
print('OUT 일본어 여자 화자',len(groups),[len(g) for g in groups],flush=True);U=[J[k] for k in groups[who%len(groups)]]
KF=[c for c in fleurs('ko_kr','FEMALE') if 6.4<=len(c[0])/c[1]<=9.5];KM=[c for c in fleurs('ko_kr','MALE') if 6.4<=len(c[0])/c[1]<=9.5]
KF.sort(key=lambda c:-move(c[0],c[1]));KM.sort(key=lambda c:-move(c[0],c[1]));print('OUT 한국어',len(KF),len(KM),'움직임 %.1f %.1f'%(move(*KF[0][:2]),move(*KM[0][:2])),flush=True)
def out(n,i,seed,y,r,t):
    z=measure(y,r,t);z['sim']=float(p@print2(y,r)) if len(y)/r>1 else float('nan');print('ROW\t%s\t%d\t%d\t%d\t'%(n,who,i,seed)+'\t'.join('%s=%.3f'%q for q in z.items()),flush=True);return z
def print2(x,r):
    y=trim(rs(x,r,16000),16000);n=max(1,min(15,round(len(y)/64000)));size=min(len(y)//n,96000);s=0
    for i in range(n): s=s+emb(y[len(y)*i//n:][:size])
    return s/np.linalg.norm(s)
R=U[0][1];p=sum(print2(c[0],R) for c in U);p/=np.linalg.norm(p)
ref=np.concatenate([U[0][0],np.zeros(R//4),U[1][0]]);line=np.concatenate([U[2][0],np.zeros(R//4)]);line=np.concatenate([line]*(1+int(6.2*R/len(line))))
for i,c in enumerate(KF[:6]): out('진짜 한국인',i,0,c[0],c[1],c[2])
m=CB('cb-q8_0.gguf','co-q8_0.gguf',3,0);m.voice(ref,R,'v.gguf');m.voice(np.concatenate([line,np.zeros(R//4),ref]),R,'some.gguf')
def row(n,f,seeds=(1,2),**k):
    o=[]
    for i,t in enumerate(T):
        for s in seeds:
            y=m.say(f,t,seed=s,**k)
            if y is not None: o.append((out(n,i,s,y,24000,t),y))
    return o
row('지금 적당히','some.gguf',g=.3);row('차분하게','v.gguf',g=.3)
m.style('v.gguf',KF[0][0],KF[0][1],'kf.gguf');a=row('한국 여자 말투','kf.gguf',g=.3)
row('한국 여자 말투 감정.8','kf.gguf',g=.3,e=.8);row('한국 여자 말투 세기.5','kf.gguf',g=.5)
m.style('v.gguf',KF[1][0],KF[1][1],'kf2.gguf');row('한국 여자 말투2','kf2.gguf',g=.3)
m.style('v.gguf',KM[0][0],KM[0][1],'km.gguf');row('한국 남자 말투','km.gguf',g=.3)
a.sort(key=lambda q:-(q[0]['ko']+q[0]['pron']));x=np.concatenate(sum([[trim(q[1],24000),np.zeros(4800)] for q in a[:4]],[]));x=np.concatenate([x]*(1+int(6.2*24000/len(x))))
m.style('v.gguf',x,24000,'re.gguf');row('만든 한국어로 다시','re.gguf',g=.3)
for i,c in enumerate(KF[2:7]):
    t=time.time();y=m.convert('v.gguf',c[0],c[1])
    if y is None: continue
    if i==0: print('OUT 목소리 바꾸기 %.1f초 (소리 %.1f초)'%(time.time()-t,len(c[0])/c[1]))
    out('바꾸기 전',i,0,c[0],c[1],c[2]);out('목소리만 바꾸기',i,0,y,24000,c[2])
    f=lambda x,r:pyworld.harvest(rs(x,r,16000).astype(np.float64),16000,60,600)[0]
    u,w=f(c[0],c[1]),f(y,24000);n=min(len(u),len(w));k=(u[:n]>0)&(w[:n]>0);print('OUT 높낮이 따라가기 상관 %.2f'%np.corrcoef(np.log(u[:n][k]),np.log(w[:n][k]))[0,1],flush=True)
m.close()
