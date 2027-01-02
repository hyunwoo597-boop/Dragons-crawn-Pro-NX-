# 감정 지시를 알아듣는 모델 비교. 글은 모두 지어낸 것이다. 인자: talker 이름
import sys,os,subprocess,base64,re
import numpy as np, soundfile as sf, torch, pyworld
from common import rs,emb,trim
M=sys.argv[1];VD='design' in M;spk='' if VD else 'sohee'
p=subprocess.Popen(['java','-Dfile.encoding=UTF-8','-Dstdout.encoding=UTF-8','-cp','o','EmoTool',os.path.abspath('h/libvchq.so'),M+'.gguf','tok.gguf'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=open('err.txt','w'),text=True,encoding='utf-8')
def say(ins,t,seed):
    n=sum(c.isalnum() for c in t);p.stdin.write('\t'.join([spk,ins,t,str(seed),str(min(375,40+6*n)),'q.wav'])+'\n');p.stdin.flush();r=p.stdout.readline().strip()
    if not r.startswith('ok'): print('OUT',M,r,open('err.txt').read()[-400:],flush=True);return None,0
    return sf.read('q.wav')[0],int(r.split()[1])/1000
from transformers import Wav2Vec2ForCTC,Wav2Vec2Processor,Wav2Vec2PreTrainedModel,Wav2Vec2Model
K='kresnik/wav2vec2-large-xlsr-korean';kp=Wav2Vec2Processor.from_pretrained(K);km=Wav2Vec2ForCTC.from_pretrained(K).eval()
def pron(x,t):   # 글대로 또박또박 들리는 정도. 0에 가까울수록 좋다
    ids=kp.tokenizer(re.sub(r'[^가-힣 ]','',t),return_tensors='pt').input_ids
    with torch.no_grad(): o=km(kp(x,sampling_rate=16000,return_tensors='pt').input_values).logits.log_softmax(-1)
    return -float(torch.nn.functional.ctc_loss(o.transpose(0,1),ids,[o.shape[1]],[ids.shape[1]],blank=km.config.pad_token_id))/ids.shape[1]*1.0
class Head(torch.nn.Module):
    def __init__(s,c): super().__init__();s.dense=torch.nn.Linear(c.hidden_size,c.hidden_size);s.dropout=torch.nn.Dropout(0);s.out_proj=torch.nn.Linear(c.hidden_size,c.num_labels)
    def forward(s,x): return s.out_proj(torch.tanh(s.dense(x)))
class Emo(Wav2Vec2PreTrainedModel):
    def __init__(s,c): super().__init__(c);s.wav2vec2=Wav2Vec2Model(c);s.classifier=Head(c);s.post_init()
    def forward(s,x): return s.classifier(s.wav2vec2(x)[0].mean(1))
E='audeering/wav2vec2-large-robust-12-ft-emotion-msp-dim';em=Emo.from_pretrained(E).eval()   # 시험에만 쓴다: 흥분, 지배, 긍정(0~1)
def feel(x):
    x=(x-x.mean())/(x.std()+1e-7)
    with torch.no_grad(): return em(torch.from_numpy(x.astype(np.float32))[None])[0].tolist()
T={'담담':'그대는 낡은 여관의 문을 열고 들어섰다. 난롯가에는 늙은 기사가 꾸벅꾸벅 졸고 있었다.','슬픔':'그는 끝내 돌아오지 않았다. 아이는 매일 저녁 성문 앞에 앉아 기다렸다.',
   '분노':'네놈이 감히 왕국을 배신하다니! 당장 무릎을 꿇어라!','기쁨':'우와, 정말 굉장하잖아! 네가 해냈어, 드디어 해냈다고!','긴장':'쉿… 조용히 해. 저 어둠 속에 무언가가 움직이고 있어.'}
KO={'담담':'이야기꾼처럼 차분하고 따뜻하게 말한다.','슬픔':'목이 메인 듯 아주 슬프게, 천천히 말한다.','분노':'몹시 화가 나서 크게 호통친다.','기쁨':'너무 기뻐서 환호하며 신나게 말한다.','긴장':'겁에 질려 숨죽인 채 속삭인다.'}
EN={'담담':'Speak like a warm, calm storyteller.','슬픔':'Speak very sadly and slowly, voice choking with tears.','분노':'Shout in furious anger.','기쁨':'Speak with overjoyed excitement, cheering loudly.','긴장':'Whisper in fear, holding your breath.'}
V='30대 한국인 여성, 낮고 따뜻한 음색의 노련한 이야기꾼. ';VE='A Korean woman in her thirties, a seasoned storyteller with a warm, low voice. '
S='노련한 이야기꾼이 모험담을 들려주듯, 장면에 맞는 감정을 듬뿍 담아 극적으로 말한다.';SE='Narrate like a seasoned storyteller telling an adventure, dramatic and full of emotion that fits each scene.'
C={'지시 없음':lambda k:'' if not VD else V,'이야기꾼(한)':lambda k:(V if VD else '')+S,'이야기꾼(영)':lambda k:(VE if VD else '')+SE,'감정별(한)':lambda k:(V if VD else '')+KO[k],'감정별(영)':lambda k:(VE if VD else '')+EN[k]}
for n,f in C.items():
    Z=[];es=[];J=[]
    for k,t in T.items():
        for seed in (1,2):
            y,sec=say(f(k),t,seed)
            if y is None: continue
            x=rs(y,24000,16000).astype(np.float32);x=trim(x,16000).astype(np.float32);f0,_=pyworld.harvest(x.astype(np.float64),16000,70,600);v=f0[f0>0]
            a=feel(x);g=pron(x,t);mv=float(np.std(12*np.log2(v/np.median(v)))) if len(v)>30 else 0;es.append(emb(x))
            Z.append((g,mv,a[0],a[2],len(y)/24000,sec));print('ROW\t%s\t%s\t%s\t%d\t발음 %.2f 억양 %.1f 흥분 %.2f 긍정 %.2f 높이 %d 길이 %.1f 걸림 %.1f'%(M,n,k,seed,g,mv,a[0],a[2],np.median(v) if len(v) else 0,len(y)/24000,sec),flush=True)
            if seed==1: J+=[y,np.zeros(14400)]
    if not Z: continue
    e=np.stack(es);s=e@e.T;q=np.mean(Z,0);print('SUM\t%s\t%s\t발음 %.2f 억양 %.1f 흥분 %.2f±%.2f 긍정 %.2f±%.2f 같은 목소리 %.2f 배속 %.1f'%(M,n,q[0],q[1],q[2],np.std([z[2] for z in Z]),q[3],np.std([z[3] for z in Z]),(s.sum()-len(e))/(len(e)*(len(e)-1)),q[5]/q[4]),flush=True)
    sf.write('j.wav',np.concatenate(J),24000);subprocess.run('ffmpeg -v error -y -i j.wav -b:a 64k j.mp3',shell=True,check=True)
    print('MP3_BEGIN %s__%s'%(M.replace('qwen-talker-',''),n.replace(' ','_')));print(base64.b64encode(open('j.mp3','rb').read()).decode(),flush=True)
p.stdin.close()
