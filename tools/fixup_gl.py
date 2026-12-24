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
# 픽셀 계산 줄이기 (src/ob_glsl_opt.cpp)
B='Graphics/OpenGLContext/GLSL/glsl_CombinerProgramBuilder.cpp'
sub(B,'\tconst std::string strFragmentShader(ssShader.str());','\tstd::string strFragmentShader(ssShader.str());\n\tob_opt_fragment(strFragmentShader, CombinerProgramBuilder::s_cycleType);')
sub(B,'namespace glsl {','#include "ob_glsl_opt.h"\nnamespace glsl {')
U='Graphics/OpenGLContext/GLSL/glsl_CombinerProgramUniformFactory.cpp'
sub(U,'\t_addFog(_program, _uniforms);','\tob_add_uniforms(_program, _uniforms, _inputs.usesTexture() && _inputs.usesTile(0), _inputs.usesTexture() && _inputs.usesTile(1));\n\t_addFog(_program, _uniforms);')
sub(U,'namespace glsl {','void ob_add_uniforms(GLuint, glsl::UniformGroups&, bool, bool);\nnamespace glsl {')
sub(t,'\t\tif (config.generalEmulation.enableInaccurateTextureCoordinates != 0) {\n\n\t\t\tconst bool bUseBilinear','\t\tob_tex_params(_t, _pTexture, params);\n\t\tif (config.generalEmulation.enableInaccurateTextureCoordinates != 0) {\n\n\t\t\tconst bool bUseBilinear')
sub(t,'void TextureCache::activateTexture(u32 _t, CachedTexture *_pTexture)','void ob_tex_params(u32, const CachedTexture*, graphics::Context::TexParameters&);\nvoid TextureCache::activateTexture(u32 _t, CachedTexture *_pTexture)')
# 불투명한 그림은 섞기를 끄고, 한 가지 색으로 채우는 사각형은 지우기 명령으로
G='GraphicsDrawer.cpp'
sub(G,'void GraphicsDrawer::_dualSourceBlending() const\n{\n\tif (gDP.otherMode.cycleType < G_CYC_COPY) {','#include "ob_glsl_opt.h"\nvoid GraphicsDrawer::_dualSourceBlending() const\n{\n\tif (gDP.otherMode.cycleType < G_CYC_COPY && !ob_opaque()) {')
sub(G,'\tif (!_canDraw())\n\t\treturn;\n\n\tgSP.changed &= ~CHANGED_GEOMETRYMODE; // Don\'t update cull mode\n\tgSP.changed &= ~CHANGED_VIEWPORT; // Don\'t update viewport\n\tif (gSP.changed || gDP.changed)\n\t\t_updateStates(DrawingState::Rect);','\tif (!_canDraw())\n\t\treturn;\n\tif (gDP.otherMode.cycleType == G_CYC_FILL && _obFill(_ulx, _uly, _lrx, _lry))\n\t\treturn;\n\n\tgSP.changed &= ~CHANGED_GEOMETRYMODE; // Don\'t update cull mode\n\tgSP.changed &= ~CHANGED_VIEWPORT; // Don\'t update viewport\n\tif (gSP.changed || gDP.changed)\n\t\t_updateStates(DrawingState::Rect);')
sub(G,'void GraphicsDrawer::drawRect(int _ulx','''bool GraphicsDrawer::_obFill(int _ulx, int _uly, int _lrx, int _lry)
{
	FrameBuffer * pBuf = frameBufferList().getCurrent();
	if (!ob_opt_enabled('f') || pBuf == nullptr || config.video.multisampling != 0 || dwnd().isAdjustScreen() || m_depthCopyMode != BgDepthCopyMode::eNone || config.generalEmulation.enableFragmentDepthWrite == 0)
		return false;
	const bool depth = isCurrentColorImageDepthImage();
	if (depth && pBuf->m_pDepthBuffer == nullptr)
		return false;
	const f32 s = pBuf->m_scale;
	const f32 x0 = std::max(gDP.scissor.ulx, f32(_ulx)) + f32(pBuf->m_originX), x1 = std::min(gDP.scissor.lrx, f32(_lrx)) + f32(pBuf->m_originX);
	const f32 y0 = std::max(gDP.scissor.uly, f32(_uly)) + f32(pBuf->m_originY), y1 = std::min(gDP.scissor.lry, f32(_lry)) + f32(pBuf->m_originY);
	if (x1 > x0 && y1 > y0) {
		gfxContext.setScissor(roundup(x0, s), roundup(y0, s), roundup(x1 - x0, s), roundup(y1 - y0, s));
		gfxContext.obClear(&gDP.rectColor.r, depth);
		gDP.changed |= CHANGED_SCISSOR | CHANGED_RENDERMODE;
	}
	return true;
}

void GraphicsDrawer::drawRect(int _ulx''')
sub('GraphicsDrawer.h','\tvoid drawRect(int _ulx','\tbool _obFill(int _ulx, int _uly, int _lrx, int _lry);\n\tvoid drawRect(int _ulx')
sub('Graphics/Context.h','\t\tvoid clearDepthBuffer();','\t\tvoid obClear(const f32 * _color, bool _depth);\n\t\tvoid clearDepthBuffer();')
sub('Graphics/Context.cpp','void Context::clearDepthBuffer()','void Context::obClear(const f32 * _color, bool _depth)\n{\n\tm_impl->obClear(_color, _depth);\n}\n\nvoid Context::clearDepthBuffer()')
sub('Graphics/ContextImpl.h','\t\tvirtual void clearDepthBuffer() = 0;','\t\tvirtual void obClear(const f32 * _color, bool _depth) = 0;\n\t\tvirtual void clearDepthBuffer() = 0;')
sub('Graphics/OpenGLContext/opengl_ContextImpl.h','\t\tvoid clearDepthBuffer() override;','\t\tvoid obClear(const f32 * _color, bool _depth) override;\n\t\tvoid clearDepthBuffer() override;')
sub('Graphics/OpenGLContext/opengl_ContextImpl.cpp','void ContextImpl::clearDepthBuffer()','void ContextImpl::obClear(const f32 * _color, bool _depth)\n{\n\tm_cachedFunctions->getCachedEnable(graphics::enable::SCISSOR_TEST)->enable(true);\n\tglClearBufferfv(GL_COLOR, 0, _color);\n\tif (_depth) {\n\t\tm_cachedFunctions->getCachedDepthMask()->setDepthMask(true);\n\t\tglClearBufferfv(GL_DEPTH, 0, _color);\n\t}\n}\n\nvoid ContextImpl::clearDepthBuffer()')
# 사각형마다 읽는 텍스처 범위를 ob_glsl_opt.cpp에 알려 준다
A='Graphics/OpenGLContext/GLSL/glsl_CombinerProgramUniformFactoryAccurate.cpp'
sub(A,'\t\tuTexCoordBounds.set(tcbounds, _force);','\t\tuTexCoordBounds.set(tcbounds, _force);\n\t\tob_tex_bounds(useTexCoordBounds, tcbounds);')
sub(A,'namespace {\nusing namespace glsl;','void ob_tex_bounds(bool, const float*);\nnamespace {\nusing namespace glsl;')
# 게임 중에 4:3 / 꽉 찬 화면을 바꿀 수 있게
sub('DisplayWindow.h','\tstatic DisplayWindow & get();','\tvoid obSetAspect(int _aspect);\n\tstatic DisplayWindow & get();')
sub('DisplayWindow.cpp','void DisplayWindow::_setBufferSize()','void DisplayWindow::obSetAspect(int _aspect)\n{\n\tconfig.frameBufferEmulation.aspect = _aspect;\n\t_setBufferSize();\n\tupdateScale();\n}\n\nvoid DisplayWindow::_setBufferSize()')
sub('FrameBuffer.h','\tvoid renderBuffer();','\tvoid renderBuffer();\n\tvoid obResize() { if (config.frameBufferEmulation.enableOverscan == 0) m_overscan.init(); }')
sub('FrameBuffer.h','#include "Textures.h"','#include "Config.h"\n#include "Textures.h"')
# 화면(기본 버퍼)이 glClearBufferfv로는 안 지워지는 드라이버가 있어 glClear로 지운다
sub('Graphics/OpenGLContext/opengl_ContextImpl.cpp','\tif (m_glInfo.isGLES2) {\n\t\tm_cachedFunctions->getCachedClearColor()','\tif (true) {\n\t\tm_cachedFunctions->getCachedClearColor()')
# 꽉 찬 화면에서는 게임이 비워 둔 얇은 테두리까지 채운다
sub('FrameBuffer.cpp','\tObjectHandle readBuffer;\n\n\tif (pFilteredBuffer->m_pTexture->frameBufferTexture == CachedTexture::fbMultiSample) {\n\t\tpFilteredBuffer->resolveMultisampledTexture(true);','\tif (config.frameBufferEmulation.aspect == Config::aStretch && pNextBuffer == nullptr) {\n\t\tconst s32 w = static_cast<s32>(wnd.getWidth()), h = static_cast<s32>(wnd.getHeight());\n\t\tif (dstCoord[0] - hOffset < w / 20 && hOffset + w - dstCoord[2] < w / 20 && dstCoord[1] - vOffset < h / 20 && vOffset + h - dstCoord[3] < h / 20) {\n\t\t\tdstCoord[0] = hOffset; dstCoord[1] = vOffset; dstCoord[2] = hOffset + w; dstCoord[3] = vOffset + h;\n\t\t}\n\t}\n\n\tObjectHandle readBuffer;\n\n\tif (pFilteredBuffer->m_pTexture->frameBufferTexture == CachedTexture::fbMultiSample) {\n\t\tpFilteredBuffer->resolveMultisampledTexture(true);')
