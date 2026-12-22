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
		"It's late. I left the PC on again.",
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
	desert_dialogue.after_walk_line = "At least my footprints show where I've been.";
	desert_dialogue.door_appears_line = "There's another door over there.";
	script.push_back(desert_dialogue);

	WorldDialogue snow_dialogue;
	snow_dialogue.world_name = "snow forest";
	snow_dialogue.name_tag_colour = glm::vec3(0.42f, 0.55f, 0.82f);
	snow_dialogue.arrival_lines = { "It's freezing. And really quiet." };
	snow_dialogue.after_walk_line = "My steps are really loud out here.";
	snow_dialogue.door_appears_line = "Door. Between the pines.";
	snow_dialogue.prop_lines = { { "gravestone", 2.2f, "A grave. The name's worn right off." } };
	script.push_back(snow_dialogue);

	WorldDialogue flower_dialogue;
	flower_dialogue.world_name = "flower field";
	flower_dialogue.name_tag_colour = glm::vec3(0.78f, 0.2f, 0.24f);
	flower_dialogue.arrival_lines = { "That's a lot of red flowers." };
	flower_dialogue.after_walk_line = "I'm flattening every one I step on.";
	flower_dialogue.door_appears_line = "I can see a door out there.";
	script.push_back(flower_dialogue);

	WorldDialogue pool_dialogue;
	pool_dialogue.world_name = "pool rooms";
	pool_dialogue.name_tag_colour = glm::vec3(0.3f, 0.62f, 0.66f);
	pool_dialogue.arrival_lines = { "Why is it flooded? At least the water's warm." };
	pool_dialogue.after_walk_line = "My socks are never going to dry.";
	pool_dialogue.door_appears_line = "Door at the end of the hall.";
	script.push_back(pool_dialogue);

	WorldDialogue stair_dialogue;
	stair_dialogue.world_name = "stairwell";
	stair_dialogue.name_tag_colour = glm::vec3(0.55f, 0.5f, 0.42f);
	stair_dialogue.arrival_lines = { "Stairs going down. I can't see the bottom." };
	stair_dialogue.door_appears_line = "A door. Maybe this one's the way out.";
	// Shut doors in wall belong to floors she passes, first one is close to arrival
	stair_dialogue.landmark_lines = { { glm::vec3(1.2f, 0.0f, 8.0f - 16.0f), 1.6f, "Locked. So was the last one." } };
	script.push_back(stair_dialogue);

	WorldDialogue sky_dialogue;
	sky_dialogue.world_name = "sky mirror";
	sky_dialogue.name_tag_colour = glm::vec3(0.36f, 0.56f, 0.9f);
	sky_dialogue.arrival_lines = {
		"The floor's just sky.",
	};
	sky_dialogue.after_walk_line = "Okay, the ripples are nice.";
	sky_dialogue.after_walk_distance = 6.0f;
	sky_dialogue.door_appears_line = "There's a door out on the water.";
	script.push_back(sky_dialogue);

	return script;
}
