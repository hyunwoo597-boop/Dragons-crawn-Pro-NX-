# 음성 시험에 함께 쓰는 함수들. 앱의 유사도와 같은 방식으로 잰다. 게임 음성처럼 11kHz 8비트로 낮춘 영어 음성에서 한국어를 만든다.
import sys,os,glob,subprocess,time,wave,re
import numpy as np, onnxruntime as ort, soundfile as sf
from scipy.signal import resample_poly
from math import gcd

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
