# Tracing the unbounded world notes on the assets

## Footstep sounds
There are 36 footstep sounds in `unbounded/sounds`, six for each of six kinds of ground. I edited them from public domain recordings from OpenGameArt and Freesound. (recordings CC0 allows any use and asks for no credit)

All files are mono, 16 bit, 48000 Hz WAV. 
The Freesound recordings were originally the site's high quality MP3 previews so I had to mix them to mono, reduce the tone etc. Then I cut up each individual footstep to make up 6 individual ones of each to add variation as well as tweaking the sounds to make them more unique from each other. The snow recordings are lossless FLAC files.

| Ground | Source recordings |
|---|---|
| flowers | "Plants or ferns - Manipulation & Hit" by Vrymaa (https://freesound.org/s/770112/) and "Vegetation, grass, moss, foliage, handling, rustling, bushes, light_footsteps" by Oldome (https://freesound.org/s/853612/) |
| sand | "Walking - Sand" by Bricklover (https://freesound.org/s/560950/) |
| snow | "42 Snow and Gravel Footsteps", recorded by Corsica_S and cut into steps by Iwan Gabovitch (https://opengameart.org/content/42-snow-and-gravel-footsteps) |
| stone | "Walking in High Heels" by NachtmahrTV (https://freesound.org/s/571801/) and "Footsteps High Heels - Pavement, walk & run" by Vrymaa (https://freesound.org/s/753290/) |
| water | "Splashing Stomps Impacts Shallow Water" by ChristopherJngs (https://freesound.org/s/861370/) and "Wading in Shallow Water.wav" by ryansitz (https://freesound.org/s/342932/) |
| wood | "Steps: Socks on Wood" by Sheyvan (https://freesound.org/s/471077/) |

The sounds play through miniaudio by David Reid (also public domain).

## Textures
The texture PNGs in `unbounded/textures` are my own drawings, made in Procreate on my iPad. 
The computer screen texture, `crt_screen.png` is from https://ie.pinterest.com/pin/1032239177114918934/. The other nine textures are painted by code when the game starts (it was easier this way since they were plain or geometric)

## Other
- The bunny on the back of the character's hoodie is the bunny sprite from Terraria by Re-Logic.
- The speech bubble font is DejaVu Sans Bold.
- The lab code base uses GLFW, GLAD, GLM, stb_image by Sean Barrett and tinygltf by Syoyo Fujita. They only load files and open the window.
