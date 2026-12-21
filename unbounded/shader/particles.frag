#version 330 core

in vec2 particle_uv;
in float particle_fade;
out vec4 premultiplied_output;

uniform vec3 particle_colour;
uniform int particle_style;

void main()
{
	float coverage = particle_fade;
	if (particle_style == 1) {
		// Rain adds light only, no coverage
		premultiplied_output = vec4(particle_colour * 0.25 * coverage * (1.0 - abs(particle_uv.x)), 0.0);
		return;
	}
	if (particle_style == 3) {
		// Petal is a leaf shape
		if (abs(particle_uv.y) > 1.0 - particle_uv.x * particle_uv.x) discard;
	} else if (particle_style == 2) {
		// Snow is a small plus made of blocks, centre solid and arms softer
		ivec2 block = ivec2(floor((particle_uv * 0.5 + 0.5) * 3.0));
		bool centre_block = block.x == 1 && block.y == 1;
		bool arm_block = (block.x == 1) != (block.y == 1);
		if (!centre_block && !arm_block) discard;
		coverage *= centre_block ? 0.9 : 0.55;
	} else if (dot(particle_uv, particle_uv) > 1.0) {
		discard;
	}
	float brightness = particle_style == 4 ? 1.5 : 1.0;
	premultiplied_output = vec4(particle_colour * brightness * coverage, coverage);
}
