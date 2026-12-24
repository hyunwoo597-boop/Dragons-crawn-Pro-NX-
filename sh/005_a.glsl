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
lowp float cvg; 
layout(binding=0) uniform sampler2D uDepthTex;
layout(location=0) noperspective in vec4 vShadeColorNoperspective;
layout(location=1) in vec4 vShadeColor;
layout(location=2) in float vNumLights;
layout(location=3) in vec4 vBaryCoords;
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
void main() 
{  
  highp float fragDepth = writeDepth(); 
  lowp vec4 vec_color; 
  lowp float alpha1; 
  lowp vec3 color1, input_color; 
  lowp vec4 shadeColor = uScreenSpaceTriangle == 0 ? vShadeColor : vShadeColorNoperspective; 
#define WRAP(x, low, high) (mod((x)-(low), (high)-(low)) + (low)) 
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

  input_color = shadeColor.rgb;
  vec_color = vec4(input_color, shadeColor.a);
  alpha1 = (uPrimColor.a )*vec_color.a;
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
  color1 = (uPrimColor.rgb )*vec_color.rgb;
  if (uCvgXAlpha != 0 && alpha1 < 0.125) discard;
  lowp vec4 cmbRes = vec4(color1, alpha1);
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
