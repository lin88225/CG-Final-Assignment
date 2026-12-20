#ifndef PROCEDURAL_MESHES_H
#define PROCEDURAL_MESHES_H

#include <render/mesh_buffer.h>

#include <glm/glm.hpp>

// Low poly building blocks, every face gets its own vertices so shading stays flat
namespace mesh_builder {

	// Axis aligned box, uv comes from world position times uv_per_metre so textures tile evenly
	void add_box(MeshData &target_mesh, glm::vec3 centre, glm::vec3 half_extents, glm::vec3 face_colour, float uv_per_metre);

	// Box placed by a full transform, used for tilted branches and door parts
	void add_transformed_box(MeshData &target_mesh, const glm::mat4 &box_transform, glm::vec3 face_colour, float uv_per_metre);

	// Closed prism or cone (top_radius 0) standing on y = base_height
	void add_prism(MeshData &target_mesh, glm::vec3 base_centre, int side_count, float bottom_radius, float top_radius,
		float prism_height, glm::vec3 face_colour, float uv_per_metre, float twist_radians = 0.0f);

	// Single sided quad facing +y
	void add_flat_quad(MeshData &target_mesh, glm::vec3 centre, glm::vec2 half_size, glm::vec3 face_colour, float uv_per_metre);

	// Rough rock made from a squashed octahedron with jittered corners
	void add_rock(MeshData &target_mesh, glm::vec3 centre, glm::vec3 radii, glm::vec3 face_colour, uint32_t shape_seed);

	// Prism or cone between two points in any direction, for branches, legs and stamens
	void add_oriented_prism(MeshData &target_mesh, glm::vec3 start_point, glm::vec3 end_point, int side_count,
		float start_radius, float end_radius, glm::vec3 face_colour, float uv_per_metre);
}

// Props used by worlds, each function returns geometry in metres with origin at ground contact
namespace prop_meshes {
	MeshData build_mesa_pillar(uint32_t shape_seed);
	MeshData build_desert_rock();
	MeshData build_scrub_bush();
	MeshData build_tumbleweed();
	MeshData build_road_segment(float segment_length);

	MeshData build_bare_tree(uint32_t shape_seed, int tree_style);
	MeshData build_snowy_pine(uint32_t shape_seed);
	MeshData build_tree_stump();
	MeshData build_saguaro_cactus(uint32_t shape_seed);
	MeshData build_barrel_cactus();
	MeshData build_prickly_pear_cactus(uint32_t shape_seed);
	MeshData build_gravestone();
	MeshData build_iron_fence_section(float section_length);

	MeshData build_flower_clump(uint32_t shape_seed, bool is_distant_version);
	MeshData build_tall_stem_grass();

	MeshData build_tunnel_walls(float segment_length, float half_width, float wall_height);
	MeshData build_tunnel_ceiling(float segment_length, float half_width, float wall_height);
	MeshData build_tunnel_light_strip(float segment_length, float wall_height);
	MeshData build_pool_ladder();
	// Tiled dressing for one pool room, variant picks arches, stairs or tall windows
	MeshData build_pool_room_dressing(int variant_index);
	// Glowing openings that go with each dressing variant, drawn with an emissive material
	MeshData build_pool_room_glow(int variant_index);
	// White plaster building player steps out of in sky world, big opening faces minus z
	MeshData build_white_arrival_building();
	// Faceted glass ball, twenty sided shape split once so facets catch light like PS1 glass
	MeshData build_glass_orb();
	// Small glass vase for bedroom desk
	MeshData build_glass_vase();
	// Sixteen metres of endless stairwell falling toward minus z, rise_per_metre down per metre
	MeshData build_stairwell_segment(float rise_per_metre, float tread_depth);
	// Sloped ceiling of stairwell, kept apart so it can let key light through
	MeshData build_stairwell_ceiling(float rise_per_metre);
	// Small wall lamps, drawn with an emissive material
	MeshData build_stairwell_lamps(float rise_per_metre);

	MeshData build_house_floor();
	MeshData build_house_walls();
	MeshData build_house_ceiling();
	MeshData build_house_furniture();
	MeshData build_house_rug();
	MeshData build_house_mirror();
	MeshData build_house_lamp_shade();
	MeshData build_computer_screen();

	MeshData build_door_frame();
	MeshData build_door_leaf();
	MeshData build_door_light_plane();
	MeshData build_empty_door_frame();
	MeshData build_stepping_slab();
	MeshData build_outside_ground();

}

#endif
