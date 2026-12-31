# Chatterbox(폰용으로 줄인 판)의 발음, 닮음, 감정 재기. 공개 음성만 쓴다: LibriSpeech(CC BY 4.0), FLEURS 한국어(CC BY 4.0)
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
def f0(y,r):
    f,_=pyworld.harvest(low(y,r).astype(np.float64),16000,60,600);f=f[f>0]
    return (12*np.log2(np.median(f)/100),float(np.std(12*np.log2(f/np.median(f))))) if len(f)>10 else (np.nan,np.nan)

root='LibriSpeech/dev-clean';sex={l.split('|')[0].strip():l.split('|')[1].strip() for l in open('LibriSpeech/SPEAKERS.TXT') if l[0]!=';'};G={}
for s in sorted(os.listdir(root)): G.setdefault(sex[s],[]).append(s)
s=(G['M'][:4]+G['F'][:2])[who];U=[]
for f in sorted(glob.glob(f'{root}/{s}/*/*.flac')):
    x,r=sf.read(f)
    if 5<=len(x)/r<=9: U.append(game(x,r))
    if len(U)==6: break
p=sum(print_(g,11000) for g in U);p/=np.linalg.norm(p)
ref=np.concatenate(sum([[trim(g,11000),np.zeros(2750)] for g in U[:3]],[]))
def row(n,m,f,**k):
    for i,t in enumerate(T):
        for seed in range(2):
            y=m.say(f,t,seed=seed+1,**k)
            if y is None: continue
            z=measure(y,24000,t);z['sim']=float(p@print_(y,24000)) if len(y)>30000 else float('nan')
            print('ROW\t%s\t%s\t%d\t%d\t'%(n,s,i,seed)+'\t'.join('%s=%.3f'%q for q in z.items()),flush=True)
for st,ps in ((6,0),(4,0),(3,0),(4,6),(3,5)):
    m=CB('cb-q8_0.gguf','co-q8_0.gguf',st,ps);m.voice(ref,11000,'v.gguf');n='%d단계 원본%d초'%(st,ps or 10);row(n,m,'v.gguf')
    print('OUT',n,'문장당 %.1f초, 메모리 %dMB'%(np.mean(m.ms)/1000,m.mem),flush=True)
    if st==4 and ps==0: M=m
    else: m.close()
m=M;A=1001+who*2;C={}
for k in ['ITH_NEU_XX','TAI_NEU_XX','IWW_NEU_XX','DFA_NEU_XX','IEO_NEU_XX','IEO_ANG_HI','IEO_SAD_HI','IEO_FEA_HI','IEO_HAP_HI']:
    f=f'crema_{k}.wav';subprocess.run(['curl','-fsSL','--retry','3','-o',f,f'https://media.githubusercontent.com/media/CheyneyComputerScience/CREMA-D/master/AudioWAV/{A}_{k}.wav'])
    if os.path.isfile(f): y,r=sf.read(f);C[k]=game(trim(y,r),r)
N=np.concatenate(sum([[C[k],np.zeros(2750)] for k in C if 'NEU' in k],[]));p=print_(N,11000);base=f0(C['IEO_NEU_XX'],11000)[0]
m.voice(N,11000,'n.gguf')
def emo(n,k,f,**z):
    o=f0(C[k],11000);lp=print_(np.concatenate([C[k]]*3),11000)
    for i in (1,2):
        y=m.say(f,T[i],seed=3,**z)
        if y is None: continue
        q=measure(y,24000,T[i]);h=f0(y,24000);e=print_(y,24000)
        print('EMO2\t%s\t%s\t'%(n,k[4:7])+'\t'.join('%.3f'%x for x in (o[0]-base,o[1],h[0]-base,h[1],q['pron'],float(p@e),float(lp@e),q['rate'])),flush=True)
for k in C:
    if 'NEU' in k and 'IEO' not in k: continue
    q=np.concatenate([C[k],np.zeros(2750)]);r3=np.concatenate([q]*max(1,int(np.ceil(6.2*11000/len(q)))))
    if len(q)<1.5*11000: r3=np.concatenate([q]*5)
    emo('기본',k,'n.gguf');m.voice(np.concatenate([r3,N[:44000]]),11000,'l.gguf');emo('대사6초+차분4초',k,'l.gguf')
    m.voice(np.concatenate([r3,N]),11000,'l.gguf');emo('대사6초+차분전체',k,'l.gguf');m.voice(r3,11000,'l.gguf');emo('대사만',k,'l.gguf');emo('대사만 감정.9',k,'l.gguf',e=.9,g=.3)
m.close()
