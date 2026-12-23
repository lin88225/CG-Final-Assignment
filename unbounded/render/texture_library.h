#ifndef TEXTURE_LIBRARY_H
#define TEXTURE_LIBRARY_H

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <cstdint>

// Texture pixels kept on CPU as well, so ray tracer shades with same colours as raster
struct CpuImage {
	int width = 0;
	int height = 0;
	std::vector<uint8_t> rgba_pixels;
	// Linear colour table, filled once so tracer avoids pow per sample
	std::vector<glm::vec3> linear_pixels;

	glm::vec3 sample_linear_repeat(glm::vec2 texture_coordinate) const;
	void build_linear_table();
};

struct LibraryTexture {
	GLuint gl_texture_id = 0;
	std::shared_ptr<CpuImage> cpu_image;
};

// Holds every texture by name, drawn ones load from the PNG of that name in the textures folder and the rest are painted in code
class TextureLibrary {
public:
	void create_all_textures();
	const LibraryTexture &get(const std::string &texture_name) const;
	void release_all();

private:
	void register_image(const std::string &texture_name, std::shared_ptr<CpuImage> image_data);
	std::map<std::string, LibraryTexture> textures_by_name;
};

GLuint upload_image_to_gl(const CpuImage &image_data);

#endif
