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
sub(c,'const u32 numBytes = (m_pCurFrameBuffer->m_width*m_pCurFrameBuffer->m_height) << m_pCurFrameBuffer->m_size >> 1;','const u32 numBytes = (m_pCurFrameBuffer->m_width*m_pCurFrameBuffer->m_height) << m_pCurFrameBuffer->m_size >> 1; ob_fb_addr = m_pCurFrameBuffer->m_startAddress; ob_fb_size = numBytes;')
# 셰이더 저장소 교체
st='Graphics/OpenGLContext/GLSL/glsl_ShaderStorage.cpp'
p=os.path.join(g,st); s=open(p,encoding='utf-8',newline='').read()
if 'ob_shader_cache.inl' not in s:
    a=s.index('bool ShaderStorage::saveShadersStorage('); a=s.rindex('/*',0,a); b=s.index('static\nCombinerProgramImpl * _readCombinerProgramFromStream')
    c0=s.index('bool ShaderStorage::loadShadersStorage('); d=s.index('ShaderStorage::ShaderStorage(')
    s=s[:a]+s[b:c0]+s[d:]+'\n#include "ob_shader_cache.inl"\n'
    s=s.replace('return saveShadersStorage(_combiners);','return true;')
    open(p,'w',encoding='utf-8',newline='').write(s)
sub(k,'\tm_pCurrent->update(true);\n\tm_combiners[m_pCurrent->getKey()] = m_pCurrent;','\tm_pCurrent->update(true);\n\tm_combiners[m_pCurrent->getKey()] = m_pCurrent;\n\tob_shader_add(m_pCurrent);')
sub(k,'void CombinerInfo::setCombine(u64 _mux )','void ob_shader_add(graphics::CombinerProgram*);\nvoid CombinerInfo::setCombine(u64 _mux )')
# 게임이 그려진 화면을 되읽는 곳은 배경 그림(YUV 타일)을 조립할 때뿐이다. 그때만 화면을 메모리로 복사한다.
dp='gDP.cpp'; inc(dp)
sub(dp,'\tgDP.textureImage.format = format;','\tif (format == G_IM_FMT_YUV) ob_yuv_seen = true;\n\tgDP.textureImage.format = format;')
sub(dp,'\tgDP.tiles[tile].format = format;','\tif (format == G_IM_FMT_YUV) ob_yuv_seen = true;\n\tgDP.tiles[tile].format = format;')
sub(dp,'if ((config.frameBufferEmulation.copyToRDRAM != Config::ctDisable ||','if ((config.frameBufferEmulation.copyToRDRAM != Config::ctDisable || ob_yuv_seen ||')
sub(dp,'config.frameBufferEmulation.copyToRDRAM == Config::ctSync);\n','config.frameBufferEmulation.copyToRDRAM == Config::ctSync || ob_yuv_seen);\n\tob_yuv_seen = false;\n')
sub(c,'if (config.frameBufferEmulation.copyToRDRAM == Config::CopyToRDRAM::ctDisable && config.frameBufferEmulation.fbInfoDisabled != 0)','if (!_sync && config.frameBufferEmulation.copyToRDRAM == Config::CopyToRDRAM::ctDisable && config.frameBufferEmulation.fbInfoDisabled != 0)')
sub('FrameBuffer.cpp','void FrameBufferList::renderBuffer()\n{\n','void FrameBufferList::renderBuffer()\n{\n\tif (m_pCurrent && !m_pCurrent->isAuxiliary()) { ob_fb_addr = m_pCurrent->m_startAddress; ob_fb_size = (m_pCurrent->m_width * m_pCurrent->m_height) << m_pCurrent->m_size >> 1; }\n')
