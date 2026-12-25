from PIL import Image,ImageDraw,ImageFont,ImageFilter
import math,random
S=1024; im=Image.new('RGB',(S,S)); px=ImageDraw.Draw(im)
for y in range(S):
    t=y/S; px.line([(0,y),(S,y)],fill=(int(20+26*(1-t)),int(24+14*(1-t)),int(46+34*(1-t))))
glow=Image.new('L',(S,S),0); ImageDraw.Draw(glow).ellipse((190,60,834,704),fill=150); glow=glow.filter(ImageFilter.GaussianBlur(110)); im=Image.composite(Image.new('RGB',(S,S),(176,96,48)),im,glow.point(lambda v:int(v*.62)))
d=ImageDraw.Draw(im); G=(222,184,104); G2=(140,98,44); D=(26,22,34)
def poly(p,f,o=None,w=0): d.polygon(p,fill=f); o and d.line(p+[p[0]],fill=o,width=w,joint='curve')
cx=512
# 날개: 깃털을 부채꼴로
for s in (-1,1):
    for k in range(7):
        a=math.radians(-62+k*17); L=330-k*18; w=34; bx,by=cx+s*96,372
        ex,ey=bx+s*math.cos(a)*L,by+math.sin(a)*L; nx,ny=-math.sin(a)*w*s,math.cos(a)*w
        poly([(bx-nx*.5,by-ny*.5),(bx+(ex-bx)*.7-nx,by+(ey-by)*.7-ny),(ex,ey),(bx+(ex-bx)*.7+nx,by+(ey-by)*.7+ny),(bx+nx*.5,by+ny*.5)],(196-k*10,160-k*10,96-k*7),D,7)
# 방패
def shield(m): 
    p=[(cx-190+m,196+m),(cx,160+m*1.1),(cx+190-m,196+m),(cx+186-m,430)]
    for i in range(1,12): t=i/12; p.append((cx+(186-m)*(1-t)**.8,430+(250-m*1.3)*t))
    p.append((cx,684-m*1.4))
    for i in range(11,0,-1): t=i/12; p.append((cx-(186-m)*(1-t)**.8,430+(250-m*1.3)*t))
    p.append((cx-186+m,430)); return p
poly(shield(0),G,D,12); poly(shield(26),G2); poly(shield(36),(96,24,34)); half=[q for q in shield(36) if q[0]<=cx]+[(cx,196)]; 
mask=Image.new('L',(S,S),0); ImageDraw.Draw(mask).polygon(shield(36),fill=255); r=Image.new('L',(S,S),0); ImageDraw.Draw(r).rectangle((cx,0,S,S),fill=255); from PIL import ImageChops
im.paste((126,34,42),mask=ImageChops.multiply(mask,r)); d=ImageDraw.Draw(im)
# 칼
poly([(cx-24,250),(cx,110),(cx+24,250),(cx+20,520),(cx-20,520)],(232,234,242),D,9); poly([(cx,112),(cx+24,250),(cx+20,520),(cx,520)],(176,182,200)); d.line([(cx,140),(cx,516)],fill=(120,126,150),width=5)
d.rounded_rectangle((cx-104,512,cx+104,546),16,fill=G,outline=D,width=8); d.rounded_rectangle((cx-17,540,cx+17,624),8,fill=(92,58,34),outline=D,width=7); d.ellipse((cx-28,610,cx+28,666),fill=G,outline=D,width=8)
# 글씨
F='/usr/share/fonts/opentype/noto/NotoSerifCJK-Bold.ttc'; f=ImageFont.truetype(F,150,index=1)
def text(s,y,f,fill,sw): 
    w=d.textlength(s,font=f); d.text(((S-w)/2,y),s,font=f,fill=fill,stroke_width=sw,stroke_fill=D)
text('오우거배틀',690,f,(246,226,170),12); f2=ImageFont.truetype(F,108,index=1); text('64',858,f2,G,10)
d.rectangle((0,0,S-1,S-1),outline=G2,width=16)
im=im.resize((256,256),Image.LANCZOS); im.save('icon_dist.jpg',quality=92,subsampling=0); im.resize((512,512),0).save('icon_dist_view.png'); import os; print(os.path.getsize('icon_dist.jpg'))
