varying vec2 vTexCoord;
uniform samplerExternalOES uTexture;
uniform float uAlpha;
uniform float uHasAlpha;

uniform float uCrystalBackgroundOpacity;

vec3 crystalRgb(vec4 texel) { return texel.rgb; }
vec4 crystalComposite(vec4 texel);

void shade() {
    gl_FragColor = crystalComposite(texture2D(uTexture, vTexCoord)) * uAlpha;
}
