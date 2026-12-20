#ifndef CONTROLS_CARD_TEXT_H
#define CONTROLS_CARD_TEXT_H

#include <render/dialogue_bubble.h>

// Words on controls card, kept apart from drawing so tests can check each row fits
// Add or reword rows here, card grows taller by itself
inline ControlsCardContent build_controls_card_content()
{
	ControlsCardContent card_content;
	card_content.title = "Before you go";
	card_content.left_column_heading = "Walking";
	card_content.left_column_rows = {
		"W or Up: walk",
		"S or Down: step back",
		"A D or arrows: turn",
		"Shift: run",
		"Right drag: turn",
		"Left drag: look round",
		"Both buttons: walk",
		"Middle button: back",
		"Wheel: zoom",
		"E or Space: next line",
		"Esc: quit",
	};
	card_content.right_column_heading = "Toggles";
	card_content.right_column_rows = {
		"F: frame rate",
		"T: ray tracing",
		"G: trace resolution",
		"Y: trace blend",
		"J: denoise",
		"O: SSAO",
		"B: bloom",
		"P: PS1 look",
		"K: pixel edges",
		"V: debug view",
		"M: mute steps",
		"N: next world",
		"F12: screenshot",
		"H: this card",
	};
	card_content.footer_text = "Press any key or click to start";
	return card_content;
}

#endif
