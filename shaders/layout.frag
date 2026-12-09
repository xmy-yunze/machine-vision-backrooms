#version 330 core
in vec3 worldPosition;
flat in int surface;
in vec2 wallUV;
flat in vec3 wallInfo;
uniform vec3 eye;
uniform sampler2D uGraffitiTex;
uniform float uTime;
uniform float uShadowBlink;
uniform vec2 storageDoor;
uniform float returnProgress;
uniform float doorSeconds;
uniform vec2 rampBounds;
uniform vec2 riseBounds;
uniform vec4 storageBounds; // minX, minZ, maxX, maxZ
uniform int storageLampIndex;
uniform float storageLightsOut;
uniform vec3 archivePosition;
uniform float storageDoorAngle;
uniform int lampCount;
uniform vec3 lamps[32];
out vec4 color;

float getLightFlicker(float t)
{
    const float interval = 20.0;
    const float duration = 0.6;
    float phase = mod(t, interval);
    // First fault at 20 seconds, then a short burst every 20 seconds.
    // Outside the burst, bypass all instability and keep full brightness.
    if (t < interval || phase >= duration)
        return 1.0;

    // Subtle current instability, rapid glitches, and occasional blackouts.
    float slow = sin(t * 4.0) * 0.08 + 0.92;
    float fast = step(0.82, fract(sin(t * 18.5) * 43758.5453)) * 0.5;
    float blackout = step(0.96, fract(sin(t * 2.3) * 12345.67)) * 0.85;
    return clamp(slow - fast - blackout, 0.05, 1.0);
}

float grain(vec3 p)
{
    return fract(sin(dot(p, vec3(13.1, 79.3, 38.7))) * 43758.5453);
}

float seam(vec2 point)
{
    vec2 cell = fract(point);
    float edge = min(min(cell.x, cell.y), min(1.0 - cell.x, 1.0 - cell.y));
    return smoothstep(0.012, 0.025, edge);
}

float wallHash(vec2 p)
{
    vec3 h = fract(p.xyx * vec3(0.1031, 0.1030, 0.0973));
    h += dot(h, h.yzx + 33.33);
    return fract((h.x + h.y) * h.z);
}

float graffitiStamp(vec2 relative, vec2 key, vec2 halfTexel, bool secondary, float footprint)
{
    float chance = secondary ? 0.42 : 1.0;
    if (wallHash(key + vec2(4.7, 18.3)) > chance)
        return 0.0;

    vec2 jitter = vec2(wallHash(key + vec2(12.6, 5.4)),
                       wallHash(key + vec2(2.2, 36.7))) - 0.5;
    vec2 center = vec2(secondary ? 2.65 : 1.45, secondary ? 0.68 : 1.55) + jitter * vec2(1.10, 0.70);
    float scale = wallHash(key + vec2(31.7, 10.3));
    float size = secondary ? mix(0.65, 1.05, scale) : mix(1.95, 2.55, scale);
    vec2 delta = relative - center;
    if (dot(delta, delta) > 0.5 * size * size)
        return 0.0;

    float angle = mix(-0.30, 0.30, wallHash(key + vec2(8.5, 25.1)));
    float c = cos(angle), s = sin(angle);
    vec2 local = mat2(c, -s, s, c) * delta / size + 0.5;
    if (any(lessThan(local, vec2(0.0))) || any(greaterThan(local, vec2(1.0))))
        return 0.0;

    const float motifs = 3.0;
    float motif = floor(wallHash(key + vec2(41.2, 7.6)) * motifs);
    float tilePixels = float(textureSize(uGraffitiTex, 0).y);
    float lod = clamp(log2(max(footprint * tilePixels / size, 1.0)),
                      0.0, max(log2(tilePixels) - 3.0, 0.0));
    // Keep trilinear samples inside this motif at both selected mip levels.
    vec2 mipMargin = halfTexel * exp2(ceil(lod));
    vec2 uv = clamp(local, mipMargin, 1.0 - mipMargin);
    vec2 atlasUV = vec2((motif + uv.x) / motifs, uv.y);
    // R8 already stores opacity: zero is bare wallpaper, one is solid ink.
    float coverage = textureLod(uGraffitiTex, atlasUV, lod).r;
    // The C++ atlas is ink opacity: 0 leaves the wall unchanged, 1 is black ink.
    // Do not invert, threshold, or discard the wall fragment; retain gray strokes.
    float ink = clamp(coverage, 0.0, 1.0);
    vec2 margin = min(local, vec2(1.0) - local);
    float feather = smoothstep(0.0, 0.05, min(margin.x, margin.y));
    return ink * feather * (secondary ? 0.83 : 1.0);
}

float scatteredGraffiti(vec3 position, vec3 normal, float height)
{
    bool xWall = abs(normal.x) > abs(normal.z);
    float along = xWall ? position.z : position.x;
    float plane = round((xWall ? position.x : position.z) / 3.0);
    float side = sign(xWall ? normal.x : normal.z);
    vec2 wall = vec2(along, height);
    // Evaluate derivatives before entering the per-stamp conditional branches.
    float footprint = max(length(dFdx(wall)), length(dFdy(wall)));
    vec2 wallKey = vec2(plane * 1.71 + side * 9.17, plane * 3.13 + (xWall ? 17.0 : 0.0));
    vec2 baseCell = floor(wall / 3.0);
    vec2 atlasSize = vec2(textureSize(uGraffitiTex, 0));
    vec2 halfTexel = 0.5 / vec2(atlasSize.x / 3.0, atlasSize.y);

    // One row of full-size drawings along every wall, with occasional small accents.
    // Max blending preserves gray strokes where decals overlap.
    float ink = 0.0;
    for (int x = -1; x <= 1; ++x)
    {
        vec2 cell = vec2(baseCell.x + float(x), 0.0);
        vec2 relative = wall - cell * 3.0;
        vec2 key = cell + wallKey;
        ink = max(ink, graffitiStamp(relative, key, halfTexel, false, footprint));
        ink = max(ink, graffitiStamp(relative, key + vec2(81.7, 124.3), halfTexel, true, footprint));
    }
    return ink;
}

float wallNoise(vec2 p)
{
    vec2 c = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(wallHash(c), wallHash(c + vec2(1, 0)), f.x),
               mix(wallHash(c + vec2(0, 1)), wallHash(c + vec2(1, 1)), f.x), f.y);
}

float stroke(vec2 p, vec2 a, vec2 b, float width, float pixel)
{
    vec2 axis = b - a;
    float along = clamp(dot(p - a, axis) / dot(axis, axis), 0.0, 1.0);
    float d = length(p - a - along * axis);
    float blur = clamp(pixel * 0.65, 0.001, 0.014);
    return 1.0 - smoothstep(max(width - blur, 0.0), width + blur, d);
}

float ellipse(vec2 p, vec2 center, vec2 radii)
{
    return length((p - center) / radii);
}

vec3 ageWall(vec3 paint, vec2 uv, float seed, float age, float detail)
{
    vec2 offset = vec2(seed * 73.0, seed * 151.0);
    float broad = wallNoise(uv * 2.7 + offset);
    float rough = wallNoise(uv * 18.0 + offset);
    float edge = smoothstep(0.025, 0.17, min(uv.x, 3.0 - uv.x));

    // Drips seed beneath the ceiling and taper downward independently.
    float drift = wallNoise(vec2(uv.y * 1.9, seed * 31.0)) - 0.5;
    float drip = wallNoise(vec2((uv.x + 0.05 * drift) * 17.0, uv.y * 0.62) + offset);
    float runoff = smoothstep(0.56, 0.88, drip + 0.20 * broad);
    runoff *= smoothstep(0.71, 2.68, uv.y + broad * 0.44) * edge;
    float mold = smoothstep(0.67, 0.92, 0.50 * rough + 0.38 * broad + 0.28 * runoff);
    paint = mix(paint, paint * vec3(0.64, 0.67, 0.57), age * (0.39 * runoff + 0.23 * mold));

    float chips = smoothstep(0.73, 0.83, 0.66 * broad + 0.27 * rough + 0.10 * drip);
    chips *= edge * age * (0.53 + 0.47 * detail);
    paint = mix(paint, vec3(0.50, 0.47, 0.39) * (0.85 + 0.19 * rough), chips * 0.78);

    if (detail > 0.01 && seed > 0.25)
    {
        float lineX = 0.44 + seed * 1.91 +
                      (wallNoise(vec2(uv.y * 11.0, seed * 91.0)) - 0.5) * 0.092;
        float crack = 1.0 - smoothstep(0.001, 0.010, abs(uv.x - lineX - 0.12 * uv.y));
        float broken = smoothstep(0.38, 0.70, wallNoise(vec2(uv.y * 7.1, seed * 42.0)));
        float extent = 1.0 - smoothstep(0.21, 0.54, abs(uv.y - (0.58 + seed * 1.8)));
        paint = mix(paint, paint * 0.55, crack * broken * extent * age * detail * 0.65);
    }
    return paint;
}

float tallyMask(vec2 p, float seed, float pixel)
{
    float mask = 0.0;
    for (int i = 0; i < 9; ++i)
    {
        float index = float(i);
        float n = wallHash(vec2(index, seed * 93.0));
        float x = 0.96 + index * 0.054 + (i > 3 ? 0.22 : 0.0);
        float y = 1.25 + n * 0.08;
        mask = max(mask, stroke(p, vec2(x, y), vec2(x + 0.037 * (n - 0.4),
                          y + 0.13 + 0.09 * n), 0.002 + 0.003 * n, pixel) * (0.40 + 0.55 * n));
    }
    mask = max(mask, stroke(p, vec2(0.94, 1.37), vec2(1.14, 1.47), 0.003, pixel) * 0.80);
    mask = max(mask, stroke(p, vec2(1.34, 1.46), vec2(1.55, 1.32), 0.004, pixel));
    float interrupted = smoothstep(0.27, 0.54, wallNoise(p * 37.0 + seed * 31.0));
    return max(mask, stroke(p, vec2(1.64, 1.51), vec2(2.14, 1.37), 0.003, pixel) * interrupted * 0.64);
}

float handMask(vec2 uv, vec2 center, float size, float angle, float seed, float worn)
{
    vec2 p = (uv - center) / size;
    float c = cos(angle), s = sin(angle);
    p = mat2(c, -s, s, c) * p;
    float shape = ellipse(p, vec2(0.0, -0.08), vec2(0.30, 0.40));
    shape = min(shape, ellipse(p, vec2(-0.28, 0.02), vec2(0.15, 0.21)));
    for (int i = 0; i < 4; ++i)
    {
        float index = float(i);
        float x = (index - 1.5) * 0.137;
        shape = min(shape, ellipse(p, vec2(x + 0.19 * x, 0.45 - abs(x) * 0.64),
                                  vec2(0.063, 0.29 - abs(x) * 0.37)));
    }
    float gaps = wallNoise(p * 10.0 + seed * 41.0);
    float edge = 1.0 - smoothstep(0.57, 1.31, shape + (gaps - 0.5) * 0.47);
    return edge * mix(0.20, 1.0, smoothstep(worn, worn + 0.32, gaps));
}

float figureMask(vec2 uv, float seed)
{
    vec2 q = uv - vec2(1.47 + (seed - 0.5) * 0.29, 0.26);
    float n = wallNoise(q * 11.0 + seed * 59.0);
    vec2 torn = vec2(wallNoise(q * 7.2 + 21.4), wallNoise(q * 7.2 + 49.7)) - 0.5;
    q += torn * vec2(0.23, 0.20);
    float head = 1.0 - smoothstep(0.36, 1.35, ellipse(q, vec2(0.03, 1.56), vec2(0.23, 0.28)));
    float body = 1.0 - smoothstep(0.37, 1.27, ellipse(q, vec2(0, 0.84), vec2(0.34, 0.72)));
    float shoulder = 1.0 - smoothstep(0.37, 1.36, ellipse(q, vec2(-0.025, 1.20), vec2(0.49, 0.25)));
    float runoff = smoothstep(0.28, 0.78, wallNoise(vec2(q.x * 29.0, q.y * 1.8) + seed * 36.0));
    return max(max(head * 0.83, shoulder), body) * (0.40 + 0.40 * n + 0.35 * runoff);
}

int glyphBits(int letter)
{
    // 3x5 bitmaps, in order B, 1, hyphen, 0, 7.
    if (letter == 0) return 15083;
    if (letter == 1) return 29850;
    if (letter == 2) return 448;
    if (letter == 3) return 31599;
    return 9383;
}

float roomNumber(vec2 p, vec2 origin, float scale)
{
    vec2 grid = (p - origin) / scale;
    if (grid.x < 0.0 || grid.y < 0.0 || grid.x >= 19.0 || grid.y >= 5.0)
        return 0.0;
    ivec2 cell = ivec2(floor(grid));
    int col = cell.x % 4;
    if (col == 3) return 0.0;
    int bit = (4 - cell.y) * 3 + col;
    return float((glyphBits(cell.x / 4) >> bit) & 1);
}

float graffitiMask(vec2 uv, float seed, float pixel)
{
    vec2 center = vec2(1.48 + (seed - 0.5) * 0.52, 1.69 + (seed - 0.5) * 0.19);
    vec2 q = (uv - center) / vec2(0.45, 0.49);
    if (any(greaterThan(abs(q), vec2(1.3))))
        return 0.0;

    float skew = (seed - 0.5) * 0.25;
    q = vec2(q.x - skew * q.y, q.y);
    float inkNoise = wallNoise(q * 9.0 + seed * 67.0);
    q += (inkNoise - 0.5) * vec2(0.062, 0.047);
    float aa = clamp(pixel / 0.45, 0.005, 0.042);

    float leftEye = 1.0 - smoothstep(0.75, 1.08, ellipse(q, vec2(-0.33, 0.23), vec2(0.125, 0.21)));
    float rightEye = 1.0 - smoothstep(0.70, 1.10, ellipse(q, vec2(0.29, 0.33), vec2(0.076, 0.11)));
    float streak = stroke(q, vec2(-0.35, 0.12), vec2(-0.39, -0.24), 0.018, pixel / 0.45);

    float smileX = q.x + 0.035;
    float curve = -0.50 + 1.12 * smileX * smileX + 0.11 * smileX;
    float slope = 2.24 * smileX + 0.11;
    float smileDistance = abs(q.y - curve) / sqrt(1.0 + slope * slope);
    float smile = (1.0 - smoothstep(0.035, 0.035 + aa, smileDistance)) *
                  (1.0 - smoothstep(0.66, 0.75, abs(smileX)));
    float mask = max(smile, max(max(leftEye, rightEye), streak * 0.74));
    float wear = wallNoise(q * 31.0 + seed * 101.0);
    return mask * mix(0.26, 1.0, smoothstep(0.15, 0.65, wear));
}

vec3 wallTrace(vec3 paint, vec2 uv, float seed, int type, float detail, float pixel)
{
    if (type == 4)
    {
        float stain = figureMask(uv, seed);
        return mix(paint, paint * vec3(0.39, 0.42, 0.39), 0.78 * stain);
    }
    // The former sealed-door rectangle is removed; retain ordinary wallpaper.
    if (type == 5) return paint;
    if (detail <= 0.01)
        return paint;
    if (type == 7)
        return mix(paint, vec3(0.10, 0.095, 0.088), 0.72 * detail * graffitiMask(uv, seed, pixel));
    if (type == 1 && uv.x > 0.8 && uv.x < 2.25 && uv.y > 1.16 && uv.y < 1.61)
        return mix(paint, paint * 0.39, tallyMask(uv, seed, pixel) * detail * 0.74);
    if (type == 2 && uv.x > 0.47 && uv.x < 2.60 && uv.y > 1.13 && uv.y < 2.53)
    {
        float first = handMask(uv, vec2(1.05, 1.58), 0.38, -0.31, seed, 0.20);
        float second = handMask(uv, vec2(1.89, 2.16), 0.29, 0.38, seed + 0.33, 0.47);
        return mix(paint, paint * vec3(0.40, 0.43, 0.42), (first * 0.61 + second * 0.43) * detail);
    }
    if (type == 3 || type == 6)
    {
        vec2 origin = type == 6 ? vec2(2.24, 1.76) : vec2(1.19, 1.53);
        float ink = roomNumber(uv, origin, 0.031);
        float erosion = smoothstep(0.12, 0.77, wallNoise(uv * 145.0 + seed * 32.0));
        if (type == 6)
        {
            ink = max(ink * 0.64, roomNumber(uv, origin + vec2(0.048, 0.12), 0.026) * 0.43);
            ink = max(ink, stroke(uv, origin + vec2(-0.045, 0.033), origin + vec2(0.60, 0.13), 0.003, pixel));
        }
        return mix(paint, paint * vec3(0.45, 0.44, 0.41), ink * (0.38 + erosion * 0.62) * detail * 0.72);
    }
    return paint;
}

bool inStorageRoom(vec3 p)
{
    return p.x >= storageBounds.x && p.x <= storageBounds.z &&
           p.z >= storageBounds.y && p.z <= storageBounds.w;
}

vec3 applySceneFog(vec3 shaded, float fogDistance)
{
    const float fogDensity = 0.12;
    float fogFactor = exp(-pow(fogDistance * fogDensity, 2.0));
    fogFactor = clamp(fogFactor, 0.0, 1.0);
    // Keep the unlit room dark instead of letting bright fog act as a light source.
    vec3 fogColor = inStorageRoom(worldPosition) && storageLightsOut > 0.5
                    ? vec3(0.014, 0.013, 0.010) : vec3(0.12, 0.11, 0.08);
    return mix(fogColor, shaded, fogFactor);
}

void main()
{
    vec3 FragPos = worldPosition;
    vec3 viewPos = eye;
    vec3 p = FragPos;
    float fogDistance = length(viewPos - FragPos);
    if (surface == 30)
    {
        color = vec4(applySceneFog(vec3(0.01, 0.01, 0.015), fogDistance), 1.0);
        return;
    }
    if (surface == 35 || surface == 36)
    {
        vec3 emissive = surface == 35 ? vec3(0.16, 0.48, 0.56) : vec3(0.42, 0.64, 0.65);
        if (storageLightsOut > 0.5)
            emissive = surface == 35 ? vec3(0.20, 0.006, 0.003) : vec3(0.28, 0.018, 0.008);
        color = vec4(applySceneFog(emissive, fogDistance), 1.0);
        return;
    }
    vec3 Normal = normalize(cross(dFdx(FragPos), dFdy(FragPos)));
    float floorY = -1.8 * clamp((p.x - rampBounds.x) / (rampBounds.y - rampBounds.x), 0.0, 1.0);
    floorY += 1.8 * clamp((p.x - riseBounds.x) / (riseBounds.y - riseBounds.x), 0.0, 1.0);
    float height = p.y - floorY;
    float speckle = grain(floor(p * 115.0));
    vec3 base = vec3(0.25, 0.28, 0.26);
    if (surface == 0)
    {
        base = mix(vec3(0.245, 0.232, 0.210), vec3(0.49, 0.47, 0.432), 0.7 * pow(speckle, 5.0));
        base *= mix(0.65, 1.0, seam(p.xz * 0.82));
    }
    else if (surface == 1)
        base = vec3(0.58, 0.61, 0.58) * mix(0.59, 1.0, seam(p.xz / 0.60)) * (0.88 + 0.12 * speckle);
    else if (surface == 2)
    {
        base = mix(vec3(0.53, 0.49, 0.41), vec3(0.69, 0.66, 0.57), smoothstep(1.04, 1.08, height));
        base = mix(base, vec3(0.60, 0.55, 0.45),
                   smoothstep(1.02, 1.03, height) * (1.0 - smoothstep(1.08, 1.09, height)) * 0.7);
        base *= mix(0.58, 1.0, smoothstep(0.08, 0.1, height)) * (0.95 + 0.05 * speckle);
        float detail = 1.0 - smoothstep(7.0, 17.0, fogDistance);
        base = ageWall(base, wallUV, wallInfo.x, wallInfo.y, detail);
        float pixel = max(length(dFdx(wallUV)), length(dFdy(wallUV)));
        if (wallInfo.z > 0.5)
            base = wallTrace(base, wallUV, wallInfo.x, int(wallInfo.z), detail, pixel);

        float ink = scatteredGraffiti(FragPos, Normal, height);
        base *= mix(vec3(1.0), vec3(0.025, 0.021, 0.018), ink * 0.97);
    }
    else if (surface == 5)
        base = vec3(0.60, 0.62, 0.59);
    else if (surface == 8)
        base = vec3(0.105, 0.12, 0.115);
    else if (surface == 9)
        base = vec3(0.25, 0.31, 0.3) * (0.90 + speckle * 0.10);
    else if (surface == 10)
        base = vec3(0.25, 0.15, 0.075);
    else if (surface == 11)
        base = vec3(0.045, 0.28, 0.14);
    else if (surface == 12)
        base = vec3(0.80, 0.84, 0.73);
    else if (surface == 13)
        base = vec3(0.38, 0.42, 0.41);
    else if (surface == 14)
        base = vec3(0.19, 0.26, 0.25);
    else if (surface == 15)
        base = mix(vec3(0.35, 0.28, 0.14), vec3(0.58, 0.44, 0.22), speckle);

    else if (surface == 20)
        base = vec3(0.24, 0.19, 0.13) * (0.88 + 0.17 * speckle);
    else if (surface == 21 || surface == 25)
    {
        float fiber = grain(floor(p * vec3(44.0, 125.0, 72.0)));
        float weathering = grain(floor(p * 17.0));
        vec3 paper = surface == 21 ? vec3(0.79, 0.72, 0.54) : vec3(0.74, 0.65, 0.46);
        base = paper * (0.75 + 0.16 * weathering + 0.11 * fiber);
    }
    else if (surface == 22)
        base = vec3(0.12, 0.13, 0.12) * (0.87 + 0.25 * speckle);
    else if (surface == 23)
        base = mix(vec3(0.34, 0.37, 0.33), vec3(0.55, 0.52, 0.43), speckle);
    else if (surface == 24)
        base = vec3(0.35, 0.39, 0.37) * (0.85 + 0.18 * speckle);
    else if (surface == 26)
        base = vec3(0.43, 0.46, 0.40) * (0.84 + 0.20 * speckle);
    else if (surface == 27)
    {
        float rib = step(0.13, fract(p.y * 28.0));
        base = vec3(0.28, 0.32, 0.24) * (0.83 + 0.13 * rib + 0.08 * speckle);
    }

    if (surface == 31)
        base = vec3(0.25, 0.31, 0.30); // original STORES door
    else if (surface == 32)
        base = vec3(0.105, 0.12, 0.115); // original dark frame
    else if (surface == 33)
        base = vec3(0.58, 0.55, 0.45); // handle and hinges
    else if (surface == 34)
        base = vec3(0.63, 0.47, 0.15); // warning stripe

    if (surface == 19)
    {
        if (returnProgress < 1.0)
            discard;
        base = vec3(0.19, 0.22, 0.22) * (0.85 + 0.18 * speckle);
    }

    float warmLevel = mix(1.0, 0.64, smoothstep(0.0, 1.0, returnProgress));
    const float ambientStrength = 0.05;
    const vec3 lightColor = vec3(1.0, 0.95, 0.82);
    const float constant = 1.0;
    const float linear = 0.09;
    const float quadratic = 0.032;

    // Keep the visible tubes and their point-light contribution in sync.
    float flickerLevel = min(getLightFlicker(uTime), uShadowBlink);
    float fixtureLevel = flickerLevel;

    vec3 illumination = vec3(0.0);
    for (int i = 0; i < lampCount; ++i)
    {
        vec3 lightPos = lamps[i];
        vec3 offset = lightPos - FragPos;
        float distanceToLight = length(offset);
        vec3 lightDir = offset / max(distanceToLight, 0.0001);
        float attenuation = 1.0 / (constant + linear * distanceToLight +
                                   quadratic * (distanceToLight * distanceToLight));
        vec3 ambient = ambientStrength * lightColor;
        vec3 diffuse = max(dot(Normal, lightDir), 0.0) * lightColor;
        ambient *= attenuation;
        diffuse *= attenuation;

        float lampLevel = (i == lampCount - 1 ? warmLevel : 1.0) * flickerLevel;
        if (i == storageLampIndex) lampLevel *= 1.0 - storageLightsOut;
        illumination += lampLevel * (ambient + diffuse);
    }

    vec3 shaded = base * illumination;
    if (surface == 3)
        shaded = fixtureLevel * lightColor;
    if (surface == 4)
        shaded = warmLevel * fixtureLevel * vec3(1.0, 0.77, 0.49);
    if (surface == 18)
    {
        float reveal = smoothstep(0.15, 0.85, doorSeconds);
        float obstruction = smoothstep(1.9, 3.4, doorSeconds);
        float edge = abs(p.x - storageDoor.x);
        float shadow = 1.0 - smoothstep(0.11, 0.21, edge);
        shaded = vec3(0.08, 0.087, 0.084) +
                 vec3(0.58, 0.43, 0.26) * reveal * (1.0 - 0.94 * shadow * obstruction);
    }
    if (storageLightsOut > 0.5 && inStorageRoom(p))
    {
        // Suppress corridor-light bleed through opaque room walls after pickup.
        float distanceToDoor = abs(p.z - storageDoor.y);
        float doorwayReach = 1.0 - smoothstep(0.0, 2.4, distanceToDoor);
        float opening = smoothstep(0.0, 25.0, abs(storageDoorAngle));
        shaded *= 0.012 + 0.22 * opening * doorwayReach;
        if (surface == 3 || surface == 4) shaded = vec3(0.002); // dead room fixture
        float slit = (1.0 - smoothstep(0.30, 0.56, abs(p.x - storageDoor.x))) *
                     (1.0 - smoothstep(0.03, 0.16, height)) * exp(-distanceToDoor * 5.0);
        shaded += vec3(0.07, 0.055, 0.025) * slit * (1.0 - opening);
        // A small red spill on nearby table/walls; keep the ceiling fixture dead.
        if (surface != 3 && surface != 4)
        {
            float archiveDistance = length(p - archivePosition);
            shaded += base * vec3(0.10, 0.003, 0.001) /
                      (1.0 + 5.0 * archiveDistance + 12.0 * archiveDistance * archiveDistance);
        }
    }
    color = vec4(applySceneFog(shaded, fogDistance), 1.0);
}
