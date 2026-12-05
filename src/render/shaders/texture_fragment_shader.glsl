varying vec2 vTexCoord;
uniform sampler2D uTexture;
uniform float uAlpha;
uniform float uSwizzle;
uniform float uHasAlpha;

uniform float uCrystalBackgroundOpacity;

vec3 crystalRgb(vec4 texel) { return mix(texel.rgb, texel.bgr, uSwizzle); }
vec4 crystalComposite(vec4 texel);

void shade() {
    gl_FragColor = crystalComposite(texture2D(uTexture, vTexCoord)) * uAlpha;
}
