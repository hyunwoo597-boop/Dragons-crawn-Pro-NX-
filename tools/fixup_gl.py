#!/usr/bin/env python3
"""GLideN64에 측정 코드를 넣는다. 인자: gliden64/src 폴더 (여러 번 실행해도 됨)"""
import sys,os
g=sys.argv[1]
def sub(p,a,b):
    p=os.path.join(g,p); s=open(p,encoding='utf-8',errors='surrogateescape',newline='').read()
    if b in s: return
    if a not in s: sys.exit('fixup_gl: %s 에서 못 찾음: %r'%(p,a[:70]))
    open(p,'w',encoding='utf-8',errors='surrogateescape',newline='').write(s.replace(a,b,1))
def inc(p):
    p=os.path.join(g,p); s=open(p,encoding='utf-8',errors='surrogateescape',newline='').read()
    if '#include "prof.h"' not in s: open(p,'w',encoding='utf-8',errors='surrogateescape',newline='').write('#include "prof.h"\n'+s)
b='Graphics/OpenGLContext/opengl_BufferedDrawer.cpp'; inc(b)
sub(b,'DrawRectParameters & _params)\n{\n\tif (!_updateRectBuffer','DrawRectParameters & _params)\n{\n\tob_prof.rects++;\n\tif (!_updateRectBuffer')
sub(b,'DrawTriangleParameters & _params)\n{\n\tif (!_updateTrianglesBuffers','DrawTriangleParameters & _params)\n{\n\tob_prof.draws++;\n\tif (!_updateTrianglesBuffers')
c='BufferCopy/ColorBufferToRDRAM.cpp'; inc(c)
sub(c,'void ColorBufferToRDRAM::copyToRDRAM(u32 _address, bool _sync)\n{\n','void ColorBufferToRDRAM::copyToRDRAM(u32 _address, bool _sync)\n{\n\tObTimer obt(ob_prof.ms_copy); (_sync ? ob_prof.copy_sync : ob_prof.copy_async)++;\n')
r='BufferCopy/RDRAMtoColorBuffer.cpp'; inc(r)
sub(r,'\tCleaner cleaner(this);\n','\tCleaner cleaner(this);\n\tObTimer obt(ob_prof.ms_from); ob_prof.from++;\n')
f='FrameBuffer.cpp'; inc(f)
sub(f,'u16 _width, bool _cfb)\n{\n\tm_startAddress','u16 _width, bool _cfb)\n{\n\tob_prof.fbnew++;\n\tm_startAddress')
t='Textures.cpp'; inc(t)
sub(t,'\t\t_loadFast(_t, pCurrent);','\t\t{ ObTimer obt(ob_prof.ms_tex); ob_prof.tex++; _loadFast(_t, pCurrent); }')
sub(t,'\t\t_loadAccurate(_t, pCurrent);','\t\t{ ObTimer obt(ob_prof.ms_tex); ob_prof.tex++; _loadAccurate(_t, pCurrent); }')
k='Combiner.cpp'; inc(k)
sub(k,'\tm_pCurrent = Combiner_Compile(key);','\t{ ObTimer obt(ob_prof.ms_shader); ob_prof.shaders++; m_pCurrent = Combiner_Compile(key); }')
# 스위치 드라이버는 텍스처마다 메모리 블록을 따로 잡으므로 보관 개수를 줄인다
sub('Textures.h','const size_t m_maxCacheSize = 8000u;','const size_t m_maxCacheSize = 2500u;')
