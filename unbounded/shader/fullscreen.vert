#version 330 core

// One triangle covers screen, corners come from vertex id so no buffer is needed
out vec2 screen_uv;

void main()
{
	vec2 corner = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
	screen_uv = corner;
	gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
