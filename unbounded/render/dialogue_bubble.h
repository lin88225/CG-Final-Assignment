#ifndef DIALOGUE_BUBBLE_H
#define DIALOGUE_BUBBLE_H

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <string>
#include <vector>

// What bubble shows this frame, filled in by DialogueDirector
struct DialogueBubbleContent {
	std::string speaker_name;
	std::string full_text;
	// Characters typed so far, rest stays hidden
	int visible_character_count = 0;
	bool show_continue_arrow = false;
	// Zero hides bubble, one is fully shown, used for pop in and out
	float appear_amount = 0.0f;
	glm::vec3 name_tag_colour = glm::vec3(0.93f, 0.6f, 0.35f);
	float time_seconds = 0.0f;
};

// What controls card shows, two columns of short rows under a tilted title tag
struct ControlsCardContent {
	std::string title;
	glm::vec3 title_colour = glm::vec3(0.55f, 0.62f, 0.85f);
	std::string left_column_heading;
	std::vector<std::string> left_column_rows;
	std::string right_column_heading;
	std::vector<std::string> right_column_rows;
	std::string footer_text;
	// Zero hides card, one is fully shown
	float appear_amount = 0.0f;
	float time_seconds = 0.0f;
};

// What name card shows, same look as controls card with one line to type in
struct NameCardContent {
	std::string title;
	std::string heading;
	std::string typed_name;
	std::string hint_text;
	std::string footer_text;
	float appear_amount = 0.0f;
	float time_seconds = 0.0f;
};

// Speech bubble in style of a cosy life sim: smooth pillow shape, tilted name tag and bobbing arrow
// Text is drawn on a coarse ui pixel grid so it matches low resolution scene underneath
class DialogueBubble {
public:
	void initialise();
	void draw(const DialogueBubbleContent &content, int framebuffer_width, int framebuffer_height);
	// Same pillow look, bigger, centred on screen, shown first thing and on H
	void draw_controls_card(const ControlsCardContent &content, int framebuffer_width, int framebuffer_height);
	// Card that asks for character name, shown before controls card
	void draw_name_card(const NameCardContent &content, int framebuffer_width, int framebuffer_height);
	void release();

	// Width in font pixels, used by director to wrap lines before typing starts
	static int measure_text_width(const std::string &text);
	// Most font pixels one line can hold inside bubble
	static int line_width_limit();
	// Most font pixels one controls card row can hold
	static int controls_card_column_width();

private:
	struct UiVertex {
		glm::vec2 pixel_position;
		glm::vec4 colour;
	};
	void add_rectangle(glm::vec2 top_left, glm::vec2 size, glm::vec4 colour);
	// One horizontal span in ui units whose two ends fade over a window pixel
	void add_feathered_row(float left, float right, float top, float height, glm::vec4 colour);
	void add_pillow_rows(glm::vec2 top_left, glm::vec2 size, float pop_scale, glm::vec4 colour);
	void add_name_tag(const std::string &tag_text, glm::vec2 top_left, glm::vec4 tag_colour);
	void submit_vertices(int framebuffer_width, int framebuffer_height);
	// Draws text one font pixel at a time, row shear tilts it like name tag
	void add_text(const std::string &text, int character_limit, glm::vec2 top_left, glm::vec4 colour, float shear_per_row);

	std::vector<UiVertex> ui_vertices;
	float ui_pixel_size = 2.0f;
	GLuint program_id = 0;
	GLuint vertex_array_id = 0;
	GLuint vertex_buffer_id = 0;
	GLint window_size_location = -1;
};

#endif
