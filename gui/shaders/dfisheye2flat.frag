#version 440

// Reprojects an Insta360 dual fisheye frame (both lenses side by side, as in the LRV proxy)
// to a flat (rectilinear) view.
// World frame: +z is the axis of the lens in the left half, +y is up, +x is right.
// The lens in the right half looks along -z.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float yaw;      // radians, positive turns the view to the right
    float pitch;    // radians, positive looks up
    float roll;     // radians
    float hfov;     // horizontal field of view of the output, radians
    float aspect;   // output width / height
    float lensFov;  // field of view of each fisheye lens, radians
};

layout(binding = 1) uniform sampler2D source;

// Equidistant fisheye: the image radius grows linearly with the angle from the lens axis.
// dir is in the lens frame (lens looks along +z), xShift selects the half of the frame.
vec4 sampleLens(vec3 dir, float xShift) {
    float theta = acos(clamp(dir.z, -1.0, 1.0));
    float phi = atan(dir.y, dir.x);
    float r = theta / (0.5 * lensFov) * 0.5;   // 0.5 is the circle radius in half-frame units
    vec2 p = vec2(0.5 + r * cos(phi), 0.5 - r * sin(phi));
    p = clamp(p, 0.0, 1.0);
    return texture(source, vec2(xShift + 0.5 * p.x, p.y));
}

void main() {
    float t = tan(0.5 * hfov);
    vec3 d = normalize(vec3((2.0 * qt_TexCoord0.x - 1.0) * t,
                            (1.0 - 2.0 * qt_TexCoord0.y) * t / aspect,
                            1.0));

    // Rotate the ray: roll about z, then pitch about x, then yaw about y
    float cr = cos(roll), sr = sin(roll);
    d = vec3(cr * d.x - sr * d.y, sr * d.x + cr * d.y, d.z);
    float cp = cos(pitch), sp = sin(pitch);
    d = vec3(d.x, cp * d.y + sp * d.z, -sp * d.y + cp * d.z);
    float cy = cos(yaw), sy = sin(yaw);
    d = vec3(cy * d.x + sy * d.z, d.y, -sy * d.x + cy * d.z);

    // Front lens looks along +z. Back lens looks along -z, so its x axis is mirrored.
    vec4 front = sampleLens(d, 0.0);
    vec4 back = sampleLens(vec3(-d.x, d.y, -d.z), 0.5);

    // Blend the two lenses across the seam (about +-5 degrees around d.z == 0)
    float w = smoothstep(-0.087, 0.087, d.z);
    fragColor = mix(back, front, w) * qt_Opacity;
}
