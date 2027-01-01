# 사용: pack_dist.py 버전 main main.npdm 출력.html 아이콘.jpg 한글패치글주소 소스주소
# 배포용. 게임 코드·롬·한글 패치·키·공식 표지는 넣지 않는다.
# 뒤에 '제목'과 필터·패치 파일을 더 주면 개인용 (표지 아이콘, 필터, 한글 패치, 타이틀 표기 지우기). 개인용은 나눠 주지 않는다.
import base64,sys,os,json
A=[os.path.abspath(x) if i in (2,3,4,5,9,10) else x for i,x in enumerate(sys.argv)]; os.chdir(os.path.dirname(os.path.abspath(__file__)))
R=lambda p:open(p,'rb').read(); b=lambda d:base64.b64encode(d).decode(); q=json.load(open('ranges_any.json')); s=open('page_dist.html').read()
for k,x,n in (('@NSP@',open('nsp.js').read(),1),('@PATCH@',open('patch.js').read(),1),('@MAIN@',b(R(A[2])),1),('@NPDM@',b(R(A[3])),1),('@ICON@',b(R(A[5])),1),('@FN@',b(R('fnsum.bin')),1),('@BLK@',b(R('blksum.bin')),1),('@PATCHED@',json.dumps(q['patched']),1),('@LINK@',A[6],1),('@SRC@',A[7],1),('@ROOT@',open('root.json').read(),1),('@PATCHNO@',str(((v:=[int(x) for x in A[1].split('.')])[0]*100-100+v[1])*65536),1),('@MINE@',json.dumps({'title':A[8],'fx':['crt-mattias.glsl',b(R(A[9]))],'patch':['OgreBattle64_KOR_fin.xdelta',b(R(A[10]))]},ensure_ascii=False) if len(A)>9 else 'null',1),('@VER@',A[1],3)): assert s.count(k)==n and '</script' not in x,k; s=s.replace(k,x)
open(A[4],'w').write(s); print(len(s)//1024,'KB')
