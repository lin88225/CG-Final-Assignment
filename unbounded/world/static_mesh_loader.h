#ifndef STATIC_MESH_LOADER_H
#define STATIC_MESH_LOADER_H

#include <render/mesh_buffer.h>

#include <string>

// Reads every mesh in a glTF or GLB file into one MeshData, node transforms baked in
// Lets a prop made in Blender replace a generated one: put it at model/props/<prop name>.glb
// Vertex colour comes from COLOR_0 if present, else material base colour, else white
bool load_static_mesh(const std::string &model_path, MeshData &output_mesh);
// Same, from glTF text already in memory, used by tests
bool load_static_mesh_from_text(const std::string &gltf_text, MeshData &output_mesh);

#endif
