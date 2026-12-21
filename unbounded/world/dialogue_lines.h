#ifndef DIALOGUE_LINES_H
#define DIALOGUE_LINES_H

#include <glm/glm.hpp>
#include <string>
#include <vector>

// Line said once when player walks near a spot in a world
struct LandmarkLine {
	glm::vec3 position;
	float trigger_radius;
	std::string text;
};

// Line said once when player walks close to any prop of a kind, such as a gravestone
struct PropLine {
	std::string prop_name;
	float trigger_radius;
	std::string text;
};

// Everything character says in one world, matched to WorldDefinition by world_name
struct WorldDialogue {
	std::string world_name;
	glm::vec3 name_tag_colour;
	std::vector<std::string> arrival_lines;
	// Used instead of arrival lines once sequence has looped
	std::vector<std::string> repeat_arrival_lines;
	std::string after_walk_line;
	float after_walk_distance = 12.0f;
	std::string door_appears_line;
	std::string idle_line_before_door;
	std::string idle_line_with_door;
	std::vector<LandmarkLine> landmark_lines;
	std::vector<PropLine> prop_lines;
};

// Name shown on bubble tag, change to name your own character
extern const char *player_speaker_name;

std::vector<WorldDialogue> build_dialogue_script();

#endif
