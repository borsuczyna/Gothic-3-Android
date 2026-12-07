#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace performance {

struct Frames {
  std::array<uint32_t,1001> histogram{};
  uint64_t count = 0, elapsedMs = 0, over33 = 0, over50 = 0;
  uint64_t maxMs = 0, streamUs = 0, streamMaxUs = 0, loadedCells = 0;

  void frame(uint64_t ms);
  void stream(uint64_t us, bool loaded);
  uint32_t percentile(unsigned percent) const;
  std::string report() const;
  };

struct Memory {
  int64_t rssKiB = -1, peakKiB = -1;
  };

Memory readMemory();
std::string deviceReport();

}
