# 한글 패치가 원본 롬에서 그대로 옮겨 쓰는 부분으로 원본 롬 16KB 구역마다 16비트 지문을 만든다 (0 = 모르는 구역). 롬 내용은 담지 않는다
import numpy as np
s=np.load('/tmp/xd/smap.npy'); d=np.fromfile('/home/claude/nx/engine/test/data/a.z64',dtype=np.uint8); src=np.full(41943040,-1,np.int32); v=s>=0; src[s[v]]=d[v]
B=16384; k=src.reshape(-1,B); ok=(k>=0).all(1); h=np.full(k.shape[0],2166136261,np.uint64)
for i in range(B): h=((h^(k[:,i]&255).astype(np.uint64))*16777619)&0xffffffff
r=((h^(h>>np.uint64(16)))&0xffff).astype(np.uint16); r[r==0]=1; r[~ok]=0; r.astype('<u2').tofile('blksum.bin'); print(ok.sum(),len(r))
