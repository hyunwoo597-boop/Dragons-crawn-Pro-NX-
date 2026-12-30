# 만들어 둔 한국어 음성의 목소리만 원본 사람으로 바꾸는 모델 견주기
import sys,json,torch,soundfile as sf,numpy as np,time,os
L=[l.rstrip('\n').split('\t') for l in open('list.tsv')];O=open('list.tsv','a');T=json.load(open('T.json'))
def put(tag,l,y,r):
    f=l[4][:-4]+'_'+tag+'.wav';sf.write(f,np.asarray(y).squeeze(),r);O.write('\t'.join([tag+' '+l[0]]+l[1:4]+[f])+'\n');O.flush()
S=[l for l in L if l[0][:2] in ('B ','H ')]
which=sys.argv[1];t0=time.time()
if which=='chatter':
    import torchaudio
    _l=torch.load;torch.load=lambda *a,**k:_l(*a,**{**k,'map_location':'cpu'})
    from chatterbox.vc import ChatterboxVC
    m=ChatterboxVC.from_pretrained('cpu');m.set_target_voice('ref.wav')
    for l in S: put('CBvc',l,m.generate(l[4]).numpy(),m.sr)
    print('OUT CBvc %.1f초/개'%((time.time()-t0)/len(S)),flush=True);del m
    from chatterbox.mtl_tts import ChatterboxMultilingualTTS
    m=ChatterboxMultilingualTTS.from_pretrained(torch.device('cpu'))
    for n,x,c in (('기본',.5,.5),('억양빼기',.5,0.),('감정',.8,.3)):
        t0=time.time()
        for i,t in enumerate(T):
            torch.manual_seed(i);put('CB',['다국어 '+n,L[0][1],str(i),'0',f'w/cb{int(x*10)}{int(c*10)}_{i}.wav'],m.generate(t,language_id='ko',audio_prompt_path='ref.wav',exaggeration=x,cfg_weight=c).numpy(),m.sr)
        print('OUT CB %.1f초/개'%((time.time()-t0)/len(T)),flush=True)
elif which=='open':
    sys.path.insert(0,'OpenVoice')
    from openvoice.api import ToneColorConverter
    m=ToneColorConverter('ov/config.json',device='cpu',enable_watermark=False) if 0 else ToneColorConverter('ov/config.json',device='cpu');m.watermark_model=None;m.load_ckpt('ov/checkpoint.pth')
    g=m.extract_se(['ref.wav'])
    for l in S:
        m.convert(l[4],m.extract_se([l[4]]),g,output_path='x.wav',tau=0.3);y,r=sf.read('x.wav');put('OV',l,y,r)
elif which=='knn':
    k=torch.hub.load('bshall/knn-vc','knn_vc',prematched=True,trust_repo=True,pretrained=True,device='cpu')
    g=k.get_matching_set(['all.wav'])
    for l in S:
        y,r=sf.read(l[4]);import scipy.signal as ss;sf.write('x.wav',ss.resample_poly(y,2,3),16000)
        put('kNN',l,k.match(k.get_features('x.wav'),g,topk=4).numpy(),16000)
print('OUT',which,'%.0f초'%(time.time()-t0),flush=True)
