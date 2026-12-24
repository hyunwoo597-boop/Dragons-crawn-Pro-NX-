// PC 시험용: 지금 그린 화면 버퍼 (GLideN64 쪽)
#include <cstdlib>
#include <cstdio>
#ifndef __SWITCH__
#include "FrameBuffer.h"
#include "Textures.h"
#include "gDP.h"
int ob_current_fbo(int* w, int* h) { FrameBuffer* b = frameBufferList().findBuffer(gDP.colorImage.address); if (!b || b->m_width != 320) for (unsigned a : {0x400u, 0x25C00u, 0x4B400u}) if (FrameBuffer* c = frameBufferList().findBuffer(a)) b = c; if (getenv("OB_RPDBG")) printf("cimg %x %d %p\n", gDP.colorImage.address, gDP.colorImage.width, (void*)b); if (!b) return 0; *w = b->m_pTexture->width; *h = b->m_pTexture->height; return (int)(unsigned)b->m_FBO; }
void ob_replay_reset() { frameBufferList().setCurrentDrawBuffer(); gDP.changed |= CHANGED_SCISSOR; }
#endif
#include "FrameBuffer.h"
#include "DisplayWindow.h"
void ob_set_aspect(int a) { dwnd().obSetAspect(a); frameBufferList().obResize(); }
