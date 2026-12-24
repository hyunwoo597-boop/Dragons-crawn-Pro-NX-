#version 460
layout(std140, binding=0) uniform UBLK {
  vec4 uFogColor;
  vec4 uCenterColor;
  vec4 uScaleColor;
  vec4 uBlendColor;
  vec4 uEnvColor;
  vec4 uPrimColor;
  float uPrimLod;
  float uK4;
  float uK5;
  int uAlphaCompareMode;
  ivec2 uFbMonochrome;
  ivec2 uFbFixedAlpha;
  int uEnableAlphaTest;
  int uCvgXAlpha;
  int uAlphaCvgSel;
  float uAlphaTestValue;
  int uDepthSource;
  float uPrimDepth;
  vec2 uScreenScale;
  vec2 uTexClamp[2];
  vec2 uTexWrap[2];
  vec2 uTexWrapEn[2];
  vec2 uTexMirrorEn[2];
  vec2 uTexClampEn[2];
  vec2 uTexSize[2];
  vec2 uShiftScale[2];
  vec2 uTexOffset[2];
  vec2 uHDRatio[2];
  vec2 uTexCoordOffset;
  vec2 uBilinearOffset;
  vec2 uCacheOffset[2];
  int uUseTexCoordBounds;
  vec4 uTexCoordBounds;
  int uScreenSpaceTriangle;
  int uCvgDest;
  int uBlendAlphaMode;
  ivec4 uBlendMux1;
  int uForceBlendCycle1;
  int uAlphaDitherMode;
  int uColorDitherMode;
  int uRenderTarget;
  vec2 uDepthScale;
  ivec4 uBlendMux2;
  int uForceBlendCycle2;
  int uTextureFilterMode;
  int uMaxAnisotropy;
  float uNoiseSeed;
};
# define IN in
# define OUT out
# define texture2D texture
  #define STVEC(pos) (step(float(pos), vec4(0.5,1.5,2.5,3.5)) - step(float(pos), vec4(-0.5,0.5,1.5,2.5))) 
const mediump int mipmapTileWidth = 256;
layout(binding=0) uniform sampler2D uTex0;
layout(binding=1) uniform sampler2D uTex1;
highp vec2 texCoord0; 
highp vec2 texCoord1; 
highp vec2 tcData0[5]; 
highp vec2 tcData1[5]; 
lowp float cvg; 
layout(binding=2) uniform sampler2D uDepthTex;
layout(location=0) noperspective in vec4 vShadeColorNoperspective;
layout(location=1) in vec4 vShadeColor;
layout(location=2) in vec2 vTexCoord;
layout(location=3) in vec2 vLodTexCoord;
layout(location=4) in float vNumLights;
layout(location=5) in vec4 vBaryCoords;
layout(location = 0, index = 0) OUT lowp vec4 fragColor;  
layout(location = 0, index = 1) OUT lowp vec4 fragColor1; 
#define LAST_FRAG_COLOR vec4(0.0) 
#define LAST_FRAG_ALPHA 1.0 
void colorDither(in lowp vec3 _threshold, inout lowp vec3 _color);
void alphaDither(in lowp float _threshold, inout lowp float _alpha);
lowp vec3 snoiseRGB();
lowp float snoiseA();
lowp float snoise();
highp float writeDepth();
highp vec2 clampWrapMirror(in highp vec2 vTexCoord, 
 in highp vec2 vWrap, in highp vec2 vClamp, 
 in lowp vec2 vClampEn, in lowp vec2 vMirrorEn ); 
void textureEngine0(in highp vec2 texCoord, out highp vec2 tcData[5]); 
void textureEngine1(in highp vec2 texCoord, out highp vec2 tcData[5]); 
#define TEX_NEAREST(name, tex, tcData) \
{ \
 name = texelFetch(tex, ivec2(tcData[0]), 0); \
} 
#define TEX_FILTER(name, tex, tcData) \
{ \
  lowp vec4 c00 = texelFetch(tex, ivec2(tcData[0]), 0); \
  lowp vec4 c01 = texelFetch(tex, ivec2(tcData[1]), 0); \
  lowp vec4 c10 = texelFetch(tex, ivec2(tcData[2]), 0); \
  lowp vec4 c11 = texelFetch(tex, ivec2(tcData[3]), 0); \
  lowp vec4 c0 = c00 + tcData[4].s * (c10-c00); \
  lowp vec4 c1 = c01 + tcData[4].s * (c11-c01); \
  name = c0 + tcData[4].t * (c1-c0); \
} 
#ifndef MAX_ANISO_SAMPLES 
#define MAX_ANISO_SAMPLES 16 
#endif 
#define TEX_FILTER_ANISO(name, tex, coord, tscale, engine) \
{ \
  highp vec2 afRawDx = dFdx(coord); \
  highp vec2 afRawDy = dFdy(coord); \
  highp vec2 afDx = afRawDx * (tscale); \
  highp vec2 afDy = afRawDy * (tscale); \
  highp float afPx2 = dot(afDx, afDx); \
  highp float afPy2 = dot(afDy, afDy); \
  highp vec2 afMajor; highp float afMax2; highp float afMin2; \
  if (afPx2 >= afPy2) { afMajor = afRawDx; afMax2 = afPx2; afMin2 = afPy2; } \
  else                { afMajor = afRawDy; afMax2 = afPy2; afMin2 = afPx2; } \
  highp float afRatio = sqrt(afMax2 / max(afMin2, 1e-6)); \
  afRatio = clamp(afRatio, 1.0, float(uMaxAnisotropy)); \
  int afTaps = int(ceil(afRatio - 0.001)); \
  lowp vec4 afAccum = vec4(0.0); \
  highp vec2 afData[5]; \
  for (int afI = 0; afI < MAX_ANISO_SAMPLES; ++afI) { \
    if (afI >= afTaps) break; \
    highp float afT = (float(afI) + 0.5) / float(afTaps) - 0.5; \
    highp vec2 afCoord = (coord) + afT * afMajor; \
    engine(afCoord, afData); \
    lowp vec4 afColor; TEX_FILTER(afColor, tex, afData); \
    afAccum += afColor; \
  } \
  name = afAccum / float(afTaps); \
} 
#define READ_TEX(name, tex, tcData, coord, tscale, engine, fbMonochrome, fbFixedAlpha) \
  { \
  if (fbMonochrome == 3) { \
    mediump ivec2 coordMono = ivec2(gl_FragCoord.xy); \
    name = texelFetch(tex, coordMono, 0); \
  } else { \
    if (uTextureFilterMode == 0) \
  { \
    TEX_NEAREST(name, tex, tcData); \
  } \
    else if (uMaxAnisotropy > 1) TEX_FILTER_ANISO(name, tex, coord, tscale, engine) \
    else TEX_FILTER(name, tex, tcData);   \
  } \
  if (fbMonochrome == 1) name = vec4(name.r); \
  else if (fbMonochrome == 2)  \
    name.rgb = vec3(dot(vec3(0.2126, 0.7152, 0.0722), name.rgb)); \
  else if (fbMonochrome == 3) {  \
    name.rgb = vec3(dot(vec3(0.2126, 0.7152, 0.0722), name.rgb)); \
    name.a = 0.0; \
  } \
  if (fbFixedAlpha == 1) name.a = 0.825; \
  } 
void main() 
{  
  highp float fragDepth = writeDepth(); 
  lowp vec4 vec_color, combined_color; 
  lowp float alpha1, alpha2; 
  lowp vec3 color1, color2, input_color; 
  lowp vec4 shadeColor = uScreenSpaceTriangle == 0 ? vShadeColor : vShadeColorNoperspective; 
#define WRAP(x, low, high) mod((x)-(low), (high)-(low)) + (low) 
  #define MUXA(pos) dot(muxA, STVEC(pos)) 
  #define MUXB(pos) dot(muxB, STVEC(pos)) 
  #define MUXPM(pos) muxPM*(STVEC(pos)) 
  #define MUXF(pos) dot(muxF, STVEC(pos)) 
  lowp vec4 lastFragColor = LAST_FRAG_COLOR; 
  lowp float lastFragAlpha = LAST_FRAG_ALPHA; 
  lowp mat4 muxPM = mat4(vec4(0.0), lastFragColor, uBlendColor, uFogColor); 
  lowp vec4 muxA = vec4(0.0, uFogColor.a, shadeColor.a, 0.0); 
  lowp vec4 muxB = vec4(0.0, lastFragAlpha, 1.0, 0.0); 
  lowp vec4 muxF = vec4(0.0, 1.0, 0.0, 0.0); 
  lowp vec4 muxp, muxm, srcColor1, srcColor2; 
  lowp float muxa, muxb, dstFactor1, dstFactor2, muxaf, muxbf; 
cvg = 1.0; 

 highp vec2 mTexCoord = vTexCoord + vec2(0.0001); 
 mTexCoord += uTexCoordOffset; 
 if (uUseTexCoordBounds != 0) 
 mTexCoord = clamp(mTexCoord, uTexCoordBounds.xy, uTexCoordBounds.zw); 
 
textureEngine0(mTexCoord, tcData0); 
textureEngine1(mTexCoord, tcData1); 
  lowp vec4 readtex0; 
 READ_TEX(readtex0, uTex0, tcData0, mTexCoord, (uShiftScale[0]*uHDRatio[0]), textureEngine0, uFbMonochrome[0], uFbFixedAlpha[0]) 
  lowp vec4 readtex1; 
  READ_TEX(readtex1, uTex1, tcData1, mTexCoord, (uShiftScale[1]*uHDRatio[1]), textureEngine1, uFbMonochrome[1], uFbFixedAlpha[1]) 
  input_color = shadeColor.rgb;
  vec_color = vec4(input_color, shadeColor.a);
  alpha1 = mix(readtex1.a,readtex0.a,uPrimColor.a);
  alpha1 = WRAP(alpha1, -0.51,1.51); 
  if (uEnableAlphaTest != 0) { 
    lowp float alphaTestValue = (uAlphaCompareMode == 3) ? snoise() : uAlphaTestValue; 
    lowp float alphaValue; 
    if ((uAlphaCvgSel != 0) && (uCvgXAlpha == 0)) { 
      alphaValue = 0.125; 
    } else { 
      alphaValue = clamp(alpha1, 0.0, 1.0); 
    } 
    if (alphaValue < alphaTestValue) discard; 
  } 
  color1 = mix(readtex1.rgb,readtex0.rgb,vec3(uPrimColor.a));
 color1 = WRAP(color1, -0.51, 1.51); 
  combined_color = vec4(color1, alpha1);
  alpha2 = (combined_color.a )*vec_color.a;
  if (uCvgXAlpha != 0 && alpha2 < 0.125) discard;
  color2 = (combined_color.rgb )*vec_color.rgb;
  lowp vec4 cmbRes = vec4(color2, alpha2);
  lowp vec4 wrappedColor = WRAP(cmbRes, -0.51, 1.51); 
  lowp vec4 clampedColor = clamp(wrappedColor, 0.0, 1.0); 
  if (uColorDitherMode == 2) { 
    colorDither(snoiseRGB(), clampedColor.rgb); 
  } 
  if (uAlphaDitherMode == 2) { 
    alphaDither(snoiseA(), clampedColor.a); 
  } 
if (uCvgXAlpha != 0) cvg *= clampedColor.a;
if (uAlphaCvgSel != 0) clampedColor.a = cvg; 
  srcColor1 = vec4(0.0); 
  dstFactor1 = 0.0; 
  muxPM[0] = clampedColor; 
  muxA[0] = clampedColor.a; 
  muxa = MUXA(uBlendMux1[1]); 
  muxB[0] = 1.0 - muxa; 
  muxb = MUXB(uBlendMux1[3]); 
  muxp = MUXPM(uBlendMux1[0]); 
  muxm = MUXPM(uBlendMux1[2]); 
  muxaf = MUXF(uBlendMux1[0]); 
  muxbf = MUXF(uBlendMux1[2]); 
  if (uForceBlendCycle1 != 0) { 
    srcColor1 = muxp * muxa + muxm * muxb; 
    dstFactor1 = muxaf * muxa + muxbf * muxb; 
    srcColor1 = clamp(srcColor1, 0.0, 1.0); 
  } else { 
    srcColor1 = muxp; 
    dstFactor1 = muxaf; 
  } 
  fragColor = srcColor1; 
  fragColor1 = vec4(dstFactor1); 
  srcColor2 = vec4(0.0); 
  dstFactor2 = 0.0; 
  muxPM[0] = srcColor1; 
  muxa = MUXA(uBlendMux2[1]); 
  muxB[0] = 1.0 - muxa; 
  muxb = MUXB(uBlendMux2[3]); 
  muxp = MUXPM(uBlendMux2[0]); 
  muxm = MUXPM(uBlendMux2[2]); 
  muxF[0] = dstFactor1; 
  muxaf = MUXF(uBlendMux2[0]); 
  muxbf = MUXF(uBlendMux2[2]); 
  if (uForceBlendCycle2 != 0) { 
    srcColor2 = muxp * muxa + muxm * muxb; 
    dstFactor2 = muxaf * muxa + muxbf * muxb; 
    srcColor2 = clamp(srcColor2, 0.0, 1.0); 
  } else { 
    srcColor2 = muxp; 
    dstFactor2 = muxaf; 
  } 
  fragColor = srcColor2; 
  fragColor1 = vec4(dstFactor2); 
if (uBlendAlphaMode != 2) { 
  lowp vec4 srcAlpha = vec4(cvg, cvg, 1.0, 0.0); 
  lowp vec4 dstFactorAlpha = vec4(1.0, 1.0, 0.0, 1.0); 
  if (uBlendAlphaMode == 0) 
    dstFactorAlpha[0] = 0.0; 
  fragColor1.a = dstFactorAlpha[uCvgDest]; 
  fragColor.a = srcAlpha[uCvgDest] + lastFragColor.a * fragColor1.a;
} else fragColor.a = clampedColor.a; 

  if (uRenderTarget == 1) { 
    fragDepth = fragColor.r; 
  } else if (uRenderTarget == 2) { 
    ivec2 coord = ivec2(gl_FragCoord.xy); 
    if (fragDepth >= texelFetch(uDepthTex, coord, 0).r) discard; 
    fragDepth = fragColor.r; 
  } 
  gl_FragDepth = fragDepth; 
} 

highp vec2 clampWrapMirror(in highp vec2 vTexCoord, in highp vec2 vWrap, 
 in highp vec2 vClamp, in lowp vec2 vWrapEn, in lowp vec2 vClampEn, in lowp vec2 vMirrorEn) 
{ 
 highp vec2 texCoord = vTexCoord; 
 highp vec2 clampedCoord = clamp(texCoord, vec2(0.0), vClamp); 
 texCoord += vClampEn*(clampedCoord-texCoord); 
   lowp vec2 needMirror = step(vWrap, mod(texCoord, 2.0*vWrap)); 
 highp vec2 invertedCoord = mod(-texCoord-vec2(1.0), vWrap);   
 texCoord += vMirrorEn*needMirror*(invertedCoord-texCoord);   
   highp vec2 wrappedCoord = mod(texCoord,vWrap); 
 texCoord += vWrapEn*(wrappedCoord-texCoord); 
 return texCoord; 
} 
highp vec2 wrap2D(in highp vec2 tc, in highp vec2 size) 
{ 
  highp float divs = floor(tc.s / size.s); 
  highp float divt = floor((tc.t + divs) / size.t); 
  return vec2(tc.s - divs * size.s, tc.t + divs - divt*size.t); 
} 
void textureEngine0(in highp vec2 texCoord, out highp vec2 tcData[5]) 
{  
  highp vec2 tileCoord = (WRAP(texCoord * uShiftScale[0] - uTexOffset[0], -1024.0, 1024.0));
  tileCoord = (tileCoord + uBilinearOffset) * uHDRatio[0] - uBilinearOffset; 
  mediump vec2 intPart = floor(tileCoord); 
  highp vec2 tc00 = clampWrapMirror(intPart, uTexWrap[0], uTexClamp[0], uTexWrapEn[0], uTexClampEn[0], uTexMirrorEn[0]); 
  highp vec2 tc11 = clampWrapMirror(intPart + vec2(1.0,1.0), uTexWrap[0], uTexClamp[0], uTexWrapEn[0], uTexClampEn[0], uTexMirrorEn[0]); 
  tcData[0] = wrap2D(tc00, uTexSize[0]) + uCacheOffset[0]; 
  tcData[3] = wrap2D(tc11, uTexSize[0]) + uCacheOffset[0]; 
  tcData[1] = vec2(tcData[0].s, tcData[3].t); 
  tcData[2] = vec2(tcData[3].s, tcData[0].t); 
  tcData[4] = tileCoord - intPart; 
}  
void textureEngine1(in highp vec2 texCoord, out highp vec2 tcData[5]) 
{  
  highp vec2 tileCoord = (WRAP(texCoord * uShiftScale[1] - uTexOffset[1], -1024.0, 1024.0)); 
  tileCoord = (tileCoord + uBilinearOffset) * uHDRatio[1] - uBilinearOffset; 
  mediump vec2 intPart = floor(tileCoord); 
  highp vec2 tc00 = clampWrapMirror(intPart, uTexWrap[1], uTexClamp[1], uTexWrapEn[1], uTexClampEn[1], uTexMirrorEn[1]); 
  highp vec2 tc11 = clampWrapMirror(intPart + vec2(1.0,1.0), uTexWrap[1], uTexClamp[1], uTexWrapEn[1], uTexClampEn[1], uTexMirrorEn[1]); 
  tcData[0] = wrap2D(tc00, uTexSize[1]) + uCacheOffset[1]; 
  tcData[3] = wrap2D(tc11, uTexSize[1]) + uCacheOffset[1]; 
  tcData[1] = vec2(tcData[0].s, tcData[3].t); 
  tcData[2] = vec2(tcData[3].s, tcData[0].t); 
  tcData[4] = tileCoord - intPart; 
}  
lowp float snoise() 
{ 
  highp vec2 coord = floor(gl_FragCoord.xy/uScreenScale);
  highp vec3 p3 = vec3(uNoiseSeed, coord); 
  p3 = fract(p3 * .1031); 
  p3 += dot(p3, p3.zyx + 31.32); 
  return fract((p3.x + p3.y) * p3.z); 
} 
void quantizeRGB(inout lowp vec3 _color) 
{ 
     _color.rgb = round(_color.rgb * 32.0)/32.0; 
} 
void quantizeA(inout lowp float _alpha) 
{ 
     _alpha = round(_alpha * 32.0)/32.0; 
} 
void colorDither(in lowp vec3 _noise, inout lowp vec3 _color)
{ 
  mediump vec3 threshold = 7.0 / 255.0 * (_noise - 0.5); 
  _color = clamp(_color + threshold,0.0,1.0); 
  quantizeRGB(_color); 
} 
void alphaDither(in lowp float _noise, inout lowp float _alpha)
{ 
  mediump float threshold = 7.0 / 255.0 * (_noise - 0.5); 
  _alpha = clamp(_alpha + threshold,0.0,1.0); 
  quantizeA(_alpha); 
} 
lowp vec3 snoiseRGB() 
{ 
  lowp float mult = 1.0; 
  highp vec2 coord = floor(mult * (gl_FragCoord.xy/uScreenScale));
  highp vec3 p3 = vec3(uNoiseSeed, coord); 
  p3 = fract(p3 * vec3(.1031, .1030, .0973)); 
  p3 += dot(p3, p3.yxz+33.33); 
  return fract((p3.xxy + p3.yxx)*p3.zyx); 
} 
lowp float snoiseA() 
{ 
  lowp float mult = 1.0; 
 
  highp vec2 coord = floor(mult * (gl_FragCoord.xy/uScreenScale));
  highp vec3 p3 = vec3(uNoiseSeed, coord); 
  p3 = fract(p3 * .1031); 
  p3 += dot(p3, p3.zyx + 31.32); 
  return fract((p3.x + p3.y) * p3.z); 
} 
highp float writeDepth()          
{ 
  if (uDepthSource != 0) return uPrimDepth; 
  return clamp((gl_FragCoord.z * 2.0 - 1.0) * uDepthScale.s + uDepthScale.t, 0.0, 1.0); 
} 
