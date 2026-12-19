// Shared by SHM/RGB and external EGLImage sampling. All offsets are source
// texels, independent of output scale, rotation and window animation.
uniform vec2 uCrystalTexel;
// sensitivity, contour protection, image protection, neutral tolerance
uniform vec4 uCrystalDetection;
uniform float uCrystalSmoothing;
uniform vec4 uCrystalBounds;

vec3 crystalColor(vec4 texel) {
    return crystalRgb(texel) / max(mix(1.0, texel.a, uHasAlpha), 0.0001);
}

vec4 crystalFetch(vec2 uv) {
    vec2 lo = uCrystalBounds.xy + uCrystalTexel * 0.5;
    vec2 hi = max(lo, uCrystalBounds.xy + uCrystalBounds.zw - uCrystalTexel * 0.5);
    vec4 raw = texture2D(uTexture, clamp(uv, lo, hi));
    return vec4(crystalRgb(raw), mix(1.0, raw.a, uHasAlpha));
}

float crystalDistance(vec4 a, vec4 b) {
    vec4 d = abs(a - b);
    return max(max(d.r, d.g), max(d.b, d.a));
}

vec4 crystalStraight(vec4 premultiplied) {
    return vec4(premultiplied.rgb / max(premultiplied.a, 0.0001), premultiplied.a);
}

float crystalDifference(vec4 center, vec2 uv) {
    return crystalDistance(center, crystalStraight(crystalFetch(uv)));
}

vec4 crystalSeed(vec4 center, vec2 uv, float tolerance) {
    // Fixed surface-space seeds: confidence cannot change when a distant glyph
    // crosses a moving ray. Validate each seed's neighbourhood as well as hue.
    vec4 seed = crystalStraight(crystalFetch(uv));
    float difference = crystalDistance(center, seed);
    // Drawing a control over translucent window chrome raises its alpha.
    // Even a small increase is distinct from a shade change within a panel.
    if (difference >= 0.04 || center.a > seed.a + 0.0012) return vec4(0.0);
    difference = max(difference, crystalDifference(center, uv + vec2(2.0, 0.0) * uCrystalTexel));
    difference = max(difference, crystalDifference(center, uv - vec2(2.0, 0.0) * uCrystalTexel));
    difference = max(difference, crystalDifference(center, uv + vec2(0.0, 2.0) * uCrystalTexel));
    difference = max(difference, crystalDifference(center, uv - vec2(0.0, 2.0) * uCrystalTexel));
    // xy: broad and exact support. zw: shallow shadows and one-level panels,
    // both requiring additional local continuity checks before use.
    // A native translucent surface can have constant alpha below one.
    // Require matching alpha, not opacity, to avoid rejecting the entire shadow.
    vec3 lift = center.rgb - seed.rgb;
    bool raised = max(max(lift.r, lift.g), lift.b) > 0.0012;
    float soft = (abs(seed.a - center.a) < 0.0012 && !raised)
        ? 1.0 - smoothstep(0.026, 0.040, difference) : 0.0;
    return vec4(1.0 - smoothstep(tolerance * 0.5, tolerance, difference),
                1.0 - smoothstep(0.0004, 0.0012, difference), soft, difference <= 0.0041 ? 1.0 : 0.0);
}

vec4 crystalEdge(vec4 center, vec2 start, vec2 end, float tolerance) {
    vec4 support = vec4(0.0);
    for (int i = 0; i < 3; ++i) {
        support = max(support, crystalSeed(center, mix(start, end, 0.2 + float(i) * 0.3), tolerance));
        if (support.y >= 0.999) break;
    }
    return support;
}

// A short, contiguous route to a flat patch only refines the contour collar;
// it never controls broad background opacity or projects remote content bands.
float crystalOpenLine(vec4 center, vec2 direction) {
    for (int i = 1; i <= 8; ++i)
        if (crystalDifference(center, vTexCoord + direction * float(i) * uCrystalTexel) > 0.0012)
            return 0.0;
    vec2 end = vTexCoord + direction * 8.0 * uCrystalTexel;
    float d = crystalDifference(center, end + vec2(2.0, 0.0) * uCrystalTexel);
    d = max(d, crystalDifference(center, end - vec2(2.0, 0.0) * uCrystalTexel));
    d = max(d, crystalDifference(center, end + vec2(0.0, 2.0) * uCrystalTexel));
    d = max(d, crystalDifference(center, end - vec2(0.0, 2.0) * uCrystalTexel));
    return d <= 0.0012 ? 1.0 : 0.0;
}

float crystalOpenBackground(vec4 center) {
    if (crystalOpenLine(center, vec2(-1.0, 0.0)) > 0.5) return 1.0;
    if (crystalOpenLine(center, vec2(1.0, 0.0)) > 0.5) return 1.0;
    if (crystalOpenLine(center, vec2(0.0, -1.0)) > 0.5) return 1.0;
    return crystalOpenLine(center, vec2(0.0, 1.0));
}

// Image texture is spatially dense at multiple distances; a thin glyph usually
// leaves uniform background above/below it. Only evaluated for exact background
// colours next to contours, avoiding a full extra sampling cost on flat areas.
float crystalImageDensity(vec4 center, float r) {
    float count = step(0.03, crystalDifference(center, vTexCoord + vec2(r, 0.0) * uCrystalTexel));
    count += step(0.03, crystalDifference(center, vTexCoord - vec2(r, 0.0) * uCrystalTexel));
    count += step(0.03, crystalDifference(center, vTexCoord + vec2(0.0, r) * uCrystalTexel));
    count += step(0.03, crystalDifference(center, vTexCoord - vec2(0.0, r) * uCrystalTexel));
    count += step(0.03, crystalDifference(center, vTexCoord + vec2(r, r) * uCrystalTexel));
    count += step(0.03, crystalDifference(center, vTexCoord - vec2(r, r) * uCrystalTexel));
    count += step(0.03, crystalDifference(center, vTexCoord + vec2(r, -r) * uCrystalTexel));
    count += step(0.03, crystalDifference(center, vTexCoord + vec2(-r, r) * uCrystalTexel));
    return count / 8.0;
}

// Accumulate support from the samples already needed by the contour mask.
// Rounding a soft shadow to 8 bits can reverse a gradient by one level. A
// single broken ray must not leave opaque dots between neighbouring controls.
void crystalNeighbour(vec4 center, vec2 offset, inout float difference,
                      inout float support, inout float variation) {
    vec4 sampleColor = crystalStraight(crystalFetch(vTexCoord + offset * uCrystalTexel));
    float d = crystalDistance(center, sampleColor);
    difference = max(difference, d);
    float close = (1.0 - smoothstep(0.009, 0.018, d))
                * (1.0 - smoothstep(0.0004, 0.0012, abs(center.a - sampleColor.a)));
    support += close;
    variation = max(variation, close * smoothstep(0.0012, 0.0035, d));
}

float crystalBackgroundMask(vec4 texel) {
    // Transparent padding is not evidence of a background. Preserve the native
    // premultiplied relationship: shade() scales RGB and original alpha together.
    float alpha = mix(1.0, texel.a, uHasAlpha);
    if (alpha <= 0.001) return 0.0;
    vec2 edge = min(vTexCoord - uCrystalBounds.xy,
                    uCrystalBounds.xy + uCrystalBounds.zw - vTexCoord) / uCrystalTexel;
    if (min(edge.x, edge.y) < 0.0) return 0.0;
    float boundary = smoothstep(0.0, mix(0.5, 2.0, uCrystalSmoothing), min(edge.x, edge.y));
    vec4 center = vec4(crystalColor(texel), alpha);
    float high = max(max(center.r, center.g), center.b);
    float low = min(min(center.r, center.g), center.b);
    float luminance = dot(center.rgb, vec3(0.2126, 0.7152, 0.0722));
    float tolerance = mix(0.003, 0.06, uCrystalDetection.w);
    float saturation = (high - low) / max(luminance, 0.1);
    float neutral = 1.0 - smoothstep(tolerance, tolerance * 2.0, saturation);
    if (neutral <= 0.0) return 0.0;

    // Max rather than average: a single contour vetoes the effect, including
    // low-contrast antialiasing and coloured subpixel fringes. Erode the mask
    // before feathering; never filter/blur the client colour or its alpha.
    float local = 1.0;
    float neighbourhood = 1.0, variation = 0.0;
    float radius = mix(1.0, 2.0, uCrystalDetection.y);
    float detailLimit = mix(0.035, 0.0015, uCrystalDetection.y);
    detailLimit *= mix(0.7, 1.4, uCrystalDetection.x);
    for (int ring = 0; ring < 3; ++ring) {
        float difference = 0.0;
        float r = ring == 0 ? 1.0 : radius;
        if (ring == 2) r += mix(0.0, 3.0, uCrystalSmoothing);
        float support = 0.0;
        crystalNeighbour(center, vec2( r, 0.0), difference, support, variation);
        crystalNeighbour(center, vec2(-r, 0.0), difference, support, variation);
        crystalNeighbour(center, vec2(0.0,  r), difference, support, variation);
        crystalNeighbour(center, vec2(0.0, -r), difference, support, variation);
        crystalNeighbour(center, vec2( r,  r), difference, support, variation);
        crystalNeighbour(center, vec2(-r, -r), difference, support, variation);
        crystalNeighbour(center, vec2( r, -r), difference, support, variation);
        crystalNeighbour(center, vec2(-r,  r), difference, support, variation);
        if (ring < 2)
            neighbourhood = min(neighbourhood, smoothstep(2.5, 4.0, support));
        float uniformity = 1.0 - smoothstep(detailLimit * mix(0.95, 0.25, uCrystalSmoothing),
                                            detailLimit, difference);
        // Feather only on the background side of the fully protected contour.
        local = min(local, ring == 2 ? mix(1.0, uniformity, 0.5) : uniformity);
    }

    // A blur request describes the backdrop filter, not which client pixels
    // are background. Opaque neutral controls still need palette evidence.
    if (local >= 0.999 && uCrystalDetection.z <= 0.0)
        return neutral * local * boundary;
    float continuity = mix(0.008, 0.04, uCrystalDetection.x);
    vec2 inset = min(uCrystalTexel * 8.0, uCrystalBounds.zw * 0.08);
    vec2 lo = uCrystalBounds.xy + inset;
    vec2 hi = uCrystalBounds.xy + uCrystalBounds.zw - inset;
    // Build a stable palette of uniform border regions. Two different edges
    // must support the colour; an isolated flat icon supplies no such evidence.
    // All pixels of the same colour see the same evidence, so lines of text
    // cannot cast opaque horizontal/vertical bands across unrelated background.
    vec4 left = crystalEdge(center, vec2(lo.x, lo.y), vec2(lo.x, hi.y), continuity);
    vec4 bottom = crystalEdge(center, vec2(lo.x, hi.y), vec2(hi.x, hi.y), continuity);
    vec4 connected = min(left, bottom);
    if (connected.x < 0.999 || (local < 0.999 && connected.y < 0.999)) {
        vec4 right = crystalEdge(center, vec2(hi.x, lo.y), vec2(hi.x, hi.y), continuity);
        connected = max(connected, min(max(left, bottom), right));
        if (connected.x < 0.999 || (local < 0.999 && connected.y < 0.999)) {
            vec4 top = crystalEdge(center, vec2(lo.x, lo.y), vec2(hi.x, lo.y), continuity);
            connected = max(connected, min(max(max(left, bottom), right), top));
        }
    }
    float confidence = mix(1.0, connected.x, uCrystalDetection.z);
    if (confidence <= 0.0 && connected.z <= 0.0) return 0.0;
    // The shallow trough between a control's highlights can be as close
    // to the border colour as a real panel. Only extend a brighter shade
    // to a contour when it leads to a flat patch, not just a thin band.
    if (connected.z <= 0.0 && local < 0.999) {
        if (connected.w < 0.999 || crystalOpenBackground(center) < 0.999)
            return 0.0;
        return neutral * boundary * confidence;
    }
    if (connected.w >= 0.999 && neighbourhood >= 0.999 && variation > 0.999)
        return neutral * boundary;
    if (local < 0.999 && connected.y > 0.0) {
        // Do not retain a collar of the original opaque background around every
        // glyph/control. Exact uniform background colours can reach its contour;
        // antialiased glyph shades do not match this strict seed tolerance.
        float density = 0.0;
        if (uCrystalDetection.z > 0.0)
            density = max(crystalImageDensity(center, 8.5), crystalImageDensity(center, 13.5));
        float uniformRegion = 1.0 - smoothstep(0.40, 0.50, density);
        if (uniformRegion < 0.999)
            uniformRegion = max(uniformRegion, crystalOpenBackground(center));
        local = max(local, connected.y * mix(1.0, uniformRegion, uCrystalDetection.z));
    }
    // Two edges must support the shade, and both inner rings must have
    // spatial support. Only a one-level panel can be completely flat here.
    float soft = neighbourhood * max(connected.w * (1.0 - connected.y), connected.z * variation);
    return neutral * boundary * max(local * confidence, soft);
}

void crystalExtrema(vec4 sampleColor, inout vec4 low, inout vec4 high, inout vec2 counts) {
    float value = dot(sampleColor.rgb, vec3(0.2126, 0.7152, 0.0722));
    if (value < dot(low.rgb, vec3(0.2126, 0.7152, 0.0722)) - 0.0012) {
        low = sampleColor; counts.x = 1.0;
    } else if (crystalDistance(sampleColor, low) <= 0.0012) counts.x += 1.0;
    if (value > dot(high.rgb, vec3(0.2126, 0.7152, 0.0722)) + 0.0012) {
        high = sampleColor; counts.y = 1.0;
    } else if (crystalDistance(sampleColor, high) <= 0.0012) counts.y += 1.0;
}

float crystalKnownBackground(vec4 color) {
    if (color.a <= 0.001) return 0.0;
    vec4 center = crystalStraight(color);
    vec2 inset = min(uCrystalTexel * 8.0, uCrystalBounds.zw * 0.08);
    vec2 lo = uCrystalBounds.xy + inset;
    vec2 hi = uCrystalBounds.xy + uCrystalBounds.zw - inset;
    // CSS panels and fractional compositing can shift a uniform background
    // by one 8-bit level relative to surface borders. The local contour still
    // requires an exact, repeated background on both sides of the stroke.
    float tolerance = 0.009;
    float left = crystalEdge(center, vec2(lo.x, lo.y), vec2(lo.x, hi.y), tolerance).x;
    float bottom = crystalEdge(center, vec2(lo.x, hi.y), vec2(hi.x, hi.y), tolerance).x;
    float support = min(left, bottom);
    if (support < 0.999) {
        float right = crystalEdge(center, vec2(hi.x, lo.y), vec2(hi.x, hi.y), tolerance).x;
        support = max(support, min(max(left, bottom), right));
        if (support < 0.999) {
            float top = crystalEdge(center, vec2(lo.x, lo.y), vec2(hi.x, lo.y), tolerance).x;
            support = max(support, min(max(max(left, bottom), right), top));
        }
    }
    return support;
}

vec4 crystalComposite(vec4 texel) {
    vec4 source = vec4(crystalRgb(texel), mix(1.0, texel.a, uHasAlpha));
    if (uCrystalBackgroundOpacity >= 1.0) return source;
    float mask = crystalBackgroundMask(texel);
    vec4 result = source * mix(1.0, uCrystalBackgroundOpacity, mask);
    if (mask > 0.0001 || source.a <= 0.001) return result;
    vec3 straight = crystalStraight(source).rgb;
    // Matting is restricted to neutral, narrow contours with flat foreground
    // cores. Coloured pixels and uncertain image content retain their source.
    if (max(max(straight.r, straight.g), straight.b)
            - min(min(straight.r, straight.g), straight.b) > 0.012) return result;
    vec4 low = source, high = source;
    vec2 counts = vec2(0.0);
    for (int ring = 1; ring <= 2; ++ring) {
        float r = float(ring);
        crystalExtrema(crystalFetch(vTexCoord + vec2(r, 0.0) * uCrystalTexel), low, high, counts);
        crystalExtrema(crystalFetch(vTexCoord - vec2(r, 0.0) * uCrystalTexel), low, high, counts);
        crystalExtrema(crystalFetch(vTexCoord + vec2(0.0, r) * uCrystalTexel), low, high, counts);
        crystalExtrema(crystalFetch(vTexCoord - vec2(0.0, r) * uCrystalTexel), low, high, counts);
        crystalExtrema(crystalFetch(vTexCoord + vec2(r, r) * uCrystalTexel), low, high, counts);
        crystalExtrema(crystalFetch(vTexCoord - vec2(r, r) * uCrystalTexel), low, high, counts);
        crystalExtrema(crystalFetch(vTexCoord + vec2(r, -r) * uCrystalTexel), low, high, counts);
        crystalExtrema(crystalFetch(vTexCoord + vec2(-r, r) * uCrystalTexel), low, high, counts);
    }
    if (min(counts.x, counts.y) < 2.0 || length(high.rgb - low.rgb) < 0.20) return result;
    vec4 delta = high - low;
    float position = dot(source - low, delta) / max(dot(delta, delta), 0.0001);
    if (position <= 0.001 || position >= 0.999) return result;
    if (crystalDistance(source, mix(low, high, position)) > 0.0045) return result;
    float lowKnown = crystalKnownBackground(low), highKnown = crystalKnownBackground(high);
    // Multiple plausible background colours are ambiguous; fail closed.
    if ((lowKnown > 0.999) == (highKnown > 0.999)) return result;
    vec4 background = lowKnown > 0.999 ? low : high;
    vec4 foreground = lowKnown > 0.999 ? high : low;
    vec4 bg = crystalStraight(background), fg = crystalStraight(foreground);
    if (foreground.a + 0.0012 < background.a) return result;
    float bgChroma = max(max(bg.r, bg.g), bg.b) - min(min(bg.r, bg.g), bg.b);
    float fgChroma = max(max(fg.r, fg.g), fg.b) - min(min(fg.r, fg.g), fg.b);
    if (bgChroma > 0.004 || fgChroma > 0.012) return result;
    // Both sides of a narrow stroke must reach the same confirmed background.
    float r = 5.5;
    float horizontal = max(crystalDifference(bg, vTexCoord + vec2(r, 0.0) * uCrystalTexel),
                           crystalDifference(bg, vTexCoord - vec2(r, 0.0) * uCrystalTexel));
    float vertical = max(crystalDifference(bg, vTexCoord + vec2(0.0, r) * uCrystalTexel),
                         crystalDifference(bg, vTexCoord - vec2(0.0, r) * uCrystalTexel));
    if (min(horizontal, vertical) > 0.0012) return result;
    float density = max(crystalImageDensity(bg, 8.5), crystalImageDensity(bg, 13.5));
    if (density >= 0.40 && crystalOpenBackground(bg) < 0.999) return result;
    float coverage = lowKnown > 0.999 ? position : 1.0 - position;
    // Remove only the already-mixed background contribution, not foreground
    // coverage. At material opacity 1 this is exactly the original RGBA.
    result = source - background * ((1.0 - coverage) * (1.0 - uCrystalBackgroundOpacity));
    result.a = clamp(result.a, 0.0, source.a);
    result.rgb = clamp(result.rgb, vec3(0.0), vec3(result.a));
    return result;
}
