#version 140

// Liquid glass material. All lengths are device pixels; y grows downwards in `vertex`
// space, while texture v grows upwards (hence the flipped y in toUv()).

uniform sampler2D texUnit;   // backdrop behind the window, same size as the window
uniform vec4 box;            // xy = centre, zw = half size
uniform vec2 texSize;
uniform float radius;        // corner radius
uniform float squircle;      // corner superellipse exponent (2 = circle)
uniform float bezel;         // width of the refracting rim
uniform float refraction;    // max inward displacement at the very edge
uniform float aberration;    // 0..1, extra spread between R/G/B displacement
uniform float blurRadius;    // small frosting
uniform float saturation;
uniform vec4 tint;           // rgb + strength in a
uniform float highlight;     // specular rim strength
uniform float opacity;

// Keeping text readable. toneTex is the backdrop shrunk to 1/8 (a box average, same orientation
// as texUnit); read with a few bilinear taps toneSpacing px apart it gives a smooth local average.
// Where that average is too bright for light text (textTone 1) the glass is frosted towards it
// and darkened to toneLimit; too dark for dark text (textTone -1), frosted and lightened.
// textTone 0: off.
uniform sampler2D toneTex;
uniform float textTone;
uniform float toneLimit;
uniform float toneSpacing;

// Shaped glass (a client's SetShapes): up to 8 boxes melted together with a smooth union.
// shapeCount == 0 draws the single `box` above.
uniform vec4 shapes[8];      // xy = centre, zw = half size
uniform float shapeRadius[8];
uniform int shapeCount;
uniform float smoothness;    // how far shapes reach out to each other (px)

in vec2 uv;
in vec2 vertex;

out vec4 fragColor;

// Rounded box whose corners are superellipse arcs (|x|^n + |y|^n = r^n) instead of circles,
// giving the continuous-curvature "squircle" corners used by macOS. n = 2 is a plain rounded box.
float sdSquircleBox(vec2 p, vec2 halfSize, float r, float n)
{
    vec2 q = abs(p) - halfSize + vec2(r);
    vec2 m = max(q, 0.0) / max(r, 1e-3);
    float corner = r * pow(pow(m.x, n) + pow(m.y, n), 1.0 / n);
    return corner + min(max(q.x, q.y), 0.0) - r;
}

// Polynomial smooth minimum: near each other, the shapes pull a liquid neck between them.
float smin(float a, float b, float k)
{
    float h = max(k - abs(a - b), 0.0) / k;
    return min(a, b) - h * h * k * 0.25;
}

float sdf(vec2 p)
{
    if (shapeCount <= 0) {
        return sdSquircleBox(p - box.xy, box.zw, radius, squircle);
    }
    float d = 1e6;
    for (int i = 0; i < 8; ++i) {
        if (i >= shapeCount) {
            break;
        }
        float di = sdSquircleBox(p - shapes[i].xy, shapes[i].zw, shapeRadius[i], squircle);
        d = smoothness > 0.01 ? smin(d, di, smoothness) : min(d, di);
    }
    return d;
}

vec2 toUv(vec2 p)
{
    return vec2(p.x / texSize.x, 1.0 - p.y / texSize.y);
}

// Keep samples inside the window: the backdrop copy only covers the window rect.
vec2 clampInside(vec2 p)
{
    return clamp(p, vec2(1.0), texSize - vec2(1.0));
}

vec3 sampleAt(vec2 p)
{
    return texture(texUnit, toUv(clampInside(p))).rgb;
}

vec3 sampleSoft(vec2 p)
{
    if (blurRadius <= 0.01) {
        return sampleAt(p);
    }
    float r = blurRadius;
    vec3 c = sampleAt(p) * 2.0;
    c += sampleAt(p + vec2( r,  r));
    c += sampleAt(p + vec2(-r,  r));
    c += sampleAt(p + vec2( r, -r));
    c += sampleAt(p + vec2(-r, -r));
    return c / 6.0;
}

float luminance(vec3 c)
{
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

void main(void)
{
    vec2 p = vertex;
    float d = sdf(p);                       // < 0 inside
    float coverage = clamp(0.5 - d, 0.0, 1.0);
    if (coverage <= 0.0) {
        fragColor = vec4(0.0);
        return;
    }

    // Outward surface normal from the SDF gradient.
    const float e = 0.75;
    vec2 grad = vec2(sdf(p + vec2(e, 0.0)) - sdf(p - vec2(e, 0.0)),
                     sdf(p + vec2(0.0, e)) - sdf(p - vec2(0.0, e)));
    vec2 n = length(grad) > 1e-4 ? normalize(grad) : vec2(0.0);

    // Lens bezel: displacement follows a quarter-circle profile, strongest at the rim and
    // flattening to zero where the bezel meets the flat centre of the glass.
    float t = max(-d, 0.0);                 // distance from the edge, inwards
    float x = clamp(1.0 - t / max(bezel, 1.0), 0.0, 1.0);
    float lens = 1.0 - sqrt(max(1.0 - x * x, 0.0));
    float offset = refraction * lens;

    vec2 dir = -n;                          // sample towards the centre: edges magnify the backdrop
    vec3 col;
    col.r = sampleSoft(p + dir * offset * (1.0 + aberration)).r;
    col.g = sampleSoft(p + dir * offset).g;
    col.b = sampleSoft(p + dir * offset * (1.0 - aberration)).b;

    // Saturation boost and a light tint.
    float luma = luminance(col);
    col = mix(vec3(luma), col, saturation);
    col = mix(col, tint.rgb, tint.a);

    // Readable text over any backdrop: measure how bright the tinted glass is around here (the
    // backdrop averaged over a couple of dozen pixels, so detail and text-sized features don't
    // matter) and, past the limit, pull it towards toneColor until it sits at the limit. Below
    // the limit nothing changes, so over a dark wallpaper the glass looks as it always did; and
    // as each area is measured on its own, half a popup over a white window darkens only there.
    if (textTone != 0.0) {
        // Smooth local average of the backdrop (tent-weighted 3x3 over the 1/8 copy), given the
        // same saturation and tint as the glass.
        vec3 around = vec3(0.0);
        float weight = 0.0;
        for (int i = -1; i <= 1; ++i) {
            for (int j = -1; j <= 1; ++j) {
                float w = (2.0 - abs(float(i))) * (2.0 - abs(float(j)));
                around += w * texture(toneTex, toUv(clampInside(p + vec2(float(i), float(j)) * toneSpacing))).rgb;
                weight += w;
            }
        }
        around = clamp(around / weight, 0.0, 1.0);
        around = mix(vec3(luminance(around)), around, saturation);
        around = mix(around, tint.rgb, tint.a);
        float l = luminance(around);
        // s: how much of the brightness (light text) or darkness (dark text) to keep. 1 at or
        // below the limit, so nothing changes there and the correction starts without an edge.
        float s = textTone > 0.0 ? (l > toneLimit ? toneLimit / max(l, 1e-3) : 1.0)
                                 : (l < toneLimit ? (1.0 - toneLimit) / max(1.0 - l, 1e-3) : 1.0);
        // Frost first, so what shows through (a window's edges and text) fades with the light,
        // then scale: darkening by a factor keeps the backdrop's hue instead of greying it.
        col = mix(col, around, clamp((1.0 - s) * 1.5, 0.0, 0.85));
        col = textTone > 0.0 ? col * s : 1.0 - (1.0 - col) * s;
    }

    // Specular rim: a thin, soft line of light, a bit stronger where the edge faces the light
    // (top-left) and fainter on the opposite side. Blended towards white rather than added,
    // so it never blows out over bright backgrounds.
    vec2 lightDir = normalize(vec2(-0.6, -1.0));
    float rimFalloff = exp(-t / max(bezel * 0.07, 0.5));            // ~1-2px wide
    float facing = 0.35 + 0.65 * pow(max(dot(n, lightDir), 0.0), 2.0)
                 + 0.3 * pow(max(dot(n, -lightDir), 0.0), 2.0);
    float stroke = 1.0 - smoothstep(0.0, 1.0, t);                    // hairline at the very edge
    float rim = clamp(highlight * (facing * rimFalloff * 0.6 + stroke * 0.35), 0.0, 1.0);
    col = mix(col, vec3(1.0), rim);

    // Very faint lift inside the bezel, like light caught in the glass.
    col = mix(col, vec3(1.0), highlight * 0.03 * lens);

    float a = coverage * opacity;
    fragColor = vec4(clamp(col, 0.0, 1.0) * a, a);
}
