#ifndef TEXTURE_LIBRARY_H
#define TEXTURE_LIBRARY_H

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <cstdint>
#include <functional>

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

// Holds every texture by name, a PNG in textures folder replaces generated version
class TextureLibrary {
public:
	void create_all_textures();
	// Paints every texture in code and saves it as a PNG in this folder, then textures/ can hold them so nothing is painted at start up
	void set_export_folder(const std::string &folder) { export_folder = folder; }
	bool is_exporting() const { return !export_folder.empty(); }
	const LibraryTexture &get(const std::string &texture_name) const;
	void release_all();

private:
	// Source paints the image only when no PNG exists for this name
	void register_image(const std::string &texture_name, const std::function<std::shared_ptr<CpuImage>()> &paint_source);
	std::map<std::string, LibraryTexture> textures_by_name;
	std::string export_folder;
};

GLuint upload_image_to_gl(const CpuImage &image_data);

#endif
