#include "dialogue_lines.h"

// Placeholder until character has a name
const char *player_speaker_name = "???";

// All spoken text lives here so lines can be rewritten without touching game logic
// Text avoids dashes and semicolons, pixel font has plain ASCII only
std::vector<WorldDialogue> build_dialogue_script()
{
	std::vector<WorldDialogue> script;

	WorldDialogue house_dialogue;
	house_dialogue.world_name = "house";
	house_dialogue.name_tag_colour = glm::vec3(0.78f, 0.36f, 0.4f);
	house_dialogue.arrival_lines = {
		"That door wasn't there this morning.",
	};
	house_dialogue.repeat_arrival_lines = { "My room again. The PC's still on." };
	// PC sits on desk in back left corner of room
	house_dialogue.landmark_lines = {
		{ glm::vec3(-1.32f, 0.0f, -1.25f), 0.75f, "Same old desktop. No new messages." },
	};
	script.push_back(house_dialogue);

	WorldDialogue desert_dialogue;
	desert_dialogue.world_name = "desert";
	desert_dialogue.name_tag_colour = glm::vec3(0.84f, 0.48f, 0.3f);
	desert_dialogue.arrival_lines = {
		"Okay. Sand. And the door's sinking.",
	};
	script.push_back(desert_dialogue);

	WorldDialogue snow_dialogue;
	snow_dialogue.world_name = "snow forest";
	snow_dialogue.name_tag_colour = glm::vec3(0.42f, 0.55f, 0.82f);
	snow_dialogue.arrival_lines = { "It's freezing. And really quiet." };
	snow_dialogue.prop_lines = { { "gravestone", 2.2f, "A grave. The name's worn right off." } };
	script.push_back(snow_dialogue);

	WorldDialogue flower_dialogue;
	flower_dialogue.world_name = "flower field";
	flower_dialogue.name_tag_colour = glm::vec3(0.78f, 0.2f, 0.24f);
	flower_dialogue.arrival_lines = { "That's a lot of red flowers." };
	script.push_back(flower_dialogue);

	WorldDialogue pool_dialogue;
	pool_dialogue.world_name = "pool rooms";
	pool_dialogue.name_tag_colour = glm::vec3(0.3f, 0.62f, 0.66f);
	pool_dialogue.arrival_lines = { "Why is it flooded? At least the water's warm." };
	script.push_back(pool_dialogue);

	WorldDialogue stair_dialogue;
	stair_dialogue.world_name = "stairwell";
	stair_dialogue.name_tag_colour = glm::vec3(0.55f, 0.5f, 0.42f);
	stair_dialogue.arrival_lines = { "Stairs going down. I can't see the bottom." };
	// Shut doors in wall belong to floors she passes, first one is close to arrival
	stair_dialogue.landmark_lines = { { glm::vec3(1.2f, 0.0f, 8.0f - 16.0f), 1.6f, "Locked. So was the last one." } };
	script.push_back(stair_dialogue);

	WorldDialogue sky_dialogue;
	sky_dialogue.world_name = "sky mirror";
	sky_dialogue.name_tag_colour = glm::vec3(0.36f, 0.56f, 0.9f);
	sky_dialogue.arrival_lines = {
		"The floor's just sky.",
	};
	script.push_back(sky_dialogue);

	return script;
}
