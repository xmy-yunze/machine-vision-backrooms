#version 330 core
layout (location = 0) in vec3 position;
layout (location = 1) in float surfaceType;
uniform mat4 transform;
out vec3 worldPosition;
flat out int surface;

void main()
{
    worldPosition = position;
    surface = int(surfaceType);
    gl_Position = transform * vec4(position, 1.0);
}
