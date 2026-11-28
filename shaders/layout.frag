#version 330 core
in vec3 worldPosition;
flat in int surface;
uniform vec3 eye;
uniform vec2 rampBounds;
uniform int lampCount;
uniform vec3 lamps[32];
uniform vec3 lampColors[32];
out vec4 color;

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

void main()
{
    vec3 p = worldPosition;
    vec3 normal = normalize(cross(dFdx(p), dFdy(p)));
    float floorY = -1.8 * clamp((p.x - rampBounds.x) / (rampBounds.y - rampBounds.x), 0.0, 1.0);
    float height = p.y - floorY;
    float speckle = grain(floor(p * 115.0));
    vec3 base = vec3(0.25, 0.28, 0.26);
    if (surface == 0)
    {
        base = mix(vec3(0.21, 0.25, 0.24), vec3(0.47, 0.51, 0.46), pow(speckle, 5.0));
        base *= mix(0.65, 1.0, seam(p.xz * 0.82));
    }
    else if (surface == 1)
        base = vec3(0.58, 0.61, 0.58) * mix(0.59, 1.0, seam(p.xz / 0.60)) * (0.88 + 0.12 * speckle);
    else if (surface == 2)
    {
        base = mix(vec3(0.28, 0.43, 0.35), vec3(0.69, 0.73, 0.67), smoothstep(1.04, 1.08, height));
        base = mix(base, vec3(0.35, 0.45, 0.40),
                   smoothstep(1.02, 1.03, height) * (1.0 - smoothstep(1.08, 1.09, height)) * 0.7);
        base *= mix(0.58, 1.0, smoothstep(0.08, 0.1, height)) * (0.95 + 0.05 * speckle);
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

    vec3 illumination = vec3(0.27, 0.30, 0.32);
    for (int i = 0; i < lampCount; ++i)
    {
        vec3 offset = lamps[i] - p;
        float distanceSquared = dot(offset, offset);
        float incidence = max(dot(normal, offset * inversesqrt(max(distanceSquared, 0.001))), 0.0);
        illumination += lampColors[i] * (0.34 + 2.1 * incidence) / (1.0 + 0.12 * distanceSquared);
    }

    vec3 shaded = base * illumination;
    if (surface == 3)
        shaded = vec3(0.86, 0.97, 1.0);
    if (surface == 4)
        shaded = vec3(1.0, 0.77, 0.49);
    float fog = 1.0 - exp(-0.033 * distance(eye, p));
    color = vec4(mix(shaded, vec3(0.065, 0.079, 0.083), fog), 1.0);
}
