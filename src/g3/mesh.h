#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace g3 {

struct Vertex {
  float pos[3];
  float nrm[3];
  float uv[2];
  float ao;      // baked ambient occlusion of the game (alpha of the vertex colour), 0..1
  float blend;   // weight of the second texture of blended terrain materials (alpha of stream 4), 0..1
  };

struct SubMesh {
  std::string           material;  // .xshmat file name
  std::vector<Vertex>   vertices;
  std::vector<uint32_t> indices;   // triangle list
  };

struct Mesh {
  std::vector<SubMesh> subMeshes;
  float bboxMin[3] = {};
  float fileBoxOff = 0;   // how far (cm) the vertices reach out of the box written in the file
  float bboxMax[3] = {};
  uint32_t declared = 0;  // submeshes the header announces
  uint32_t lost     = 0;  // of them not read: header not found, or no positions / indices
  std::string note;       // why a submesh was searched for or lost (log)
  };

// Reads a compiled static mesh (.xcmsh, eCResourceMeshComplex_PS) in all three known variants.
// Throws std::runtime_error on data it does not understand.
Mesh loadMesh(const std::vector<uint8_t>& data);

}
