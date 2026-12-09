#version 330 core
layout (location = 0) in vec3 position;
layout (location = 1) in float surfaceType;
layout (location = 2) in vec2 wallCoordinates;
layout (location = 3) in vec3 wallParameters;
uniform mat4 transform;
uniform mat4 model;
out vec3 worldPosition;
flat out int surface;
out vec2 wallUV;
flat out vec3 wallInfo;

void main()
{
    worldPosition = vec3(model * vec4(position, 1.0));
    surface = int(surfaceType);
    wallUV = wallCoordinates;
    wallInfo = wallParameters;
    gl_Position = transform * vec4(worldPosition, 1.0);
}
