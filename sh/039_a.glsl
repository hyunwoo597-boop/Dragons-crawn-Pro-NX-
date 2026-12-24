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
cvg = 1.0; 

  input_color = shadeColor.rgb;
  vec_color = vec4(input_color, shadeColor.a);
  alpha1 = (vec_color.a );
  color1 = (vec_color.rgb );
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
