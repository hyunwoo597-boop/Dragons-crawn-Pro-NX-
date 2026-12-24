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
lowp float snoise();
highp float writeDepth();
highp vec2 clampWrapMirror(in highp vec2 vTexCoord, 
 in highp vec2 vWrap, in highp vec2 vClamp, 
 in lowp vec2 vClampEn, in lowp vec2 vMirrorEn ); 
void textureEngine0(in highp vec2 texCoord, out highp vec2 tcData[5]); 
void textureEngine1(in highp vec2 texCoord, out highp vec2 tcData[5]); 
#define READ_TEX(name, tex, tcData, fbMonochrome, fbFixedAlpha) \
  { \
  if (fbMonochrome == 3) { \
    mediump ivec2 coord = ivec2(gl_FragCoord.xy); \
    name = texelFetch(tex, coord, 0); \
  } else { \
    name = texelFetch(tex, ivec2(tcData[0]),0); \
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
  lowp vec4 vec_color; 
  lowp float alpha1; 
  lowp vec3 color1, input_color; 
  lowp vec4 shadeColor = uScreenSpaceTriangle == 0 ? vShadeColor : vShadeColorNoperspective; 
#define WRAP(x, low, high) (mod((x)-(low), (high)-(low)) + (low)) 
cvg = 1.0; 

 highp vec2 mTexCoord = vTexCoord + vec2(0.0001); 
 mTexCoord += uTexCoordOffset; 
 if (uUseTexCoordBounds != 0) 
 mTexCoord = clamp(mTexCoord, uTexCoordBounds.xy, uTexCoordBounds.zw); 
 
textureEngine0(mTexCoord, tcData0); 
  lowp vec4 readtex0; 
  READ_TEX(readtex0, uTex0, tcData0, uFbMonochrome[0], uFbFixedAlpha[0]) 
  input_color = shadeColor.rgb;
  vec_color = vec4(input_color, shadeColor.a);
  alpha1 = (readtex0.a );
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
  color1 = (readtex0.rgb );
  if (uCvgXAlpha != 0 && alpha1 < 0.125) discard;
  lowp vec4 cmbRes = vec4(color1, alpha1);
  lowp vec4 clampedColor = clamp(cmbRes, 0.0, 1.0);
  fragColor = clampedColor;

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
highp float writeDepth()          
{ 
  if (uDepthSource != 0) return uPrimDepth; 
  return clamp((gl_FragCoord.z * 2.0 - 1.0) * uDepthScale.s + uDepthScale.t, 0.0, 1.0); 
} 
