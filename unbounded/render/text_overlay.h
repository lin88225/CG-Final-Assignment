#ifndef TEXT_OVERLAY_H
#define TEXT_OVERLAY_H

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <string>
#include <vector>

// Tiny 3 by 5 pixel font drawn as quads, no font library needed
class TextOverlay {
public:
	void initialise();
	void begin_frame();
	void add_text(const std::string &text, glm::vec2 top_left_pixel, float pixel_scale);
	void draw(int window_width, int window_height, glm::vec4 text_colour);
	void release();

private:
	std::vector<glm::vec2> quad_vertices;
	GLuint program_id = 0;
	GLuint vertex_array_id = 0;
	GLuint vertex_buffer_id = 0;
	GLint window_size_location = -1;
	GLint text_colour_location = -1;
};

#endif
