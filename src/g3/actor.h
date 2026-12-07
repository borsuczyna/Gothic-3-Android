#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "animation.h"
#include "mesh.h"

namespace g3 {

// A mesh of an actor (.xact: body, head of a character) in its bind pose, in the space of the actor
// (y up, centimetres, looking along +z), with the bone weights of its vertices.
struct ActorMesh {
  std::vector<Vertex>   vertices;
  std::vector<uint32_t> indices;
  std::string           texture;   // diffuse texture (name without extension)
  std::string           material;  // its material (the .xshmat name without the extension)
  std::vector<Influence> influences; // per vertex: bones (node indices of this file, see loadActorNodes), weights
  };

std::vector<ActorMesh> loadActor(const std::vector<uint8_t>& data);
bool isActorEyeMesh(const ActorMesh& mesh);

}
