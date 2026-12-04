#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "mesh.h"

namespace g3 {

// A mesh of an actor (.xact: body, head of a character) in its bind pose, in the space of the actor
// (y up, centimetres, looking along +z). Bone weights and animation: not read yet.
struct ActorMesh {
  std::vector<Vertex>   vertices;
  std::vector<uint32_t> indices;
  std::string           texture;   // diffuse texture (name without extension)
  std::string           material;  // its material (the .xshmat name without the extension)
  };

std::vector<ActorMesh> loadActor(const std::vector<uint8_t>& data);

}
