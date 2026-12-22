#version 330 core

// Ray traced frame laid over raster frame, GL blending mixes them
// While the camera moves, the traced picture is older than the raster one, so each pixel looks up where its own surface sat in the traced picture
in vec2 screen_uv;
out vec4 blended_output;

uniform sampler2D traced_texture;
uniform sampler2D scene_depth_texture;
uniform sampler2D traced_distance_texture;
uniform float blend_weight;
uniform float warp_enabled;
uniform mat4 inverse_view_projection;
uniform mat4 traced_view_projection;
uniform vec3 camera_position;
uniform vec3 traced_camera_position;
uniform vec2 traced_size;

void main()
{
	vec2 lookup_uv = screen_uv;
	float warp_weight = 1.0;
	if (warp_enabled > 0.5) {
		float scene_depth = texture(scene_depth_texture, screen_uv).r;
		bool is_sky = scene_depth >= 0.99999;
		// Surface point in world space, sky has no depth so it is placed far along its ray
		vec4 world_point = inverse_view_projection * vec4(screen_uv * 2.0 - 1.0, is_sky ? 1.0 : scene_depth * 2.0 - 1.0, 1.0);
		vec3 world_position = world_point.xyz / world_point.w;
		if (is_sky) world_position = camera_position + normalize(world_position - camera_position) * 4000.0;
		vec4 traced_clip = traced_view_projection * vec4(world_position, 1.0);
		vec2 traced_uv = traced_clip.xy / max(traced_clip.w, 1e-4) * 0.5 + 0.5;
		bool inside = traced_clip.w > 1e-4 && all(greaterThan(traced_uv, vec2(0.0))) && all(lessThan(traced_uv, vec2(1.0)));
		if (!inside) {
			warp_weight = 0.0;
		} else {
			// Nearest texel for distance, a blend of two surfaces would pass the check wrongly
			float stored_distance = texelFetch(traced_distance_texture, ivec2(traced_uv * traced_size), 0).r;
			float expected_distance = length(world_position - traced_camera_position);
			bool traced_missed = stored_distance < 0.0;
			// Sky must meet a missed ray, a surface must meet a hit at nearly the same distance, else it was hidden then
			bool agrees = is_sky ? traced_missed : (!traced_missed && abs(stored_distance - expected_distance) < 0.05 * expected_distance + 0.06);
			warp_weight = agrees ? 1.0 : 0.0;
			lookup_uv = traced_uv;
		}
	}
	blended_output = vec4(texture(traced_texture, lookup_uv).rgb, blend_weight * warp_weight);
}
