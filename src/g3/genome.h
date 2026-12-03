#pragma once

#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace g3 {

// Little-endian reader over a file of the Genome engine.
class Stream {
  public:
    Stream(const uint8_t* data, size_t size, size_t pos = 0) : d(data), n(size), p(pos) {}
    explicit Stream(const std::vector<uint8_t>& v, size_t pos = 0) : Stream(v.data(), v.size(), pos) {}

    template<class T>
    T get() {
      T v{};
      if(p+sizeof(T)>n) { bad = true; p = n; return v; }
      std::memcpy(&v,d+p,sizeof(T));
      p += sizeof(T);
      return v;
      }
    template<class T>
    T peek(size_t at) const {
      T v{};
      if(at+sizeof(T)<=n)
        std::memcpy(&v,d+at,sizeof(T));
      return v;
      }

    // strings are either inline (u16 length + chars) or u16 indices into the GENOMFLE table
    std::string str();

    void   skip(size_t s)  { if(p+s>n) { bad = true; p = n; } else p += s; }
    size_t pos()  const    { return p; }
    void   seek(size_t at) { p = at>n ? n : at; }
    size_t size() const    { return n; }
    bool   ok()   const    { return !bad; }
    const uint8_t* data() const { return d; }

    const std::vector<std::string>* table = nullptr;

  private:
    const uint8_t* d;
    size_t         n;
    size_t         p;
    bool           bad = false;
  };

// GENOMFLE container: "GENOMFLE", u16 version, u32 offset of the string table.
// Returns false when the data is not such a container.
bool readStringTable(const std::vector<uint8_t>& d, std::vector<std::string>& out, size_t& tableOffset);

struct Property {
  std::string_view name;
  std::string_view type;
  const uint8_t*   data = nullptr;
  uint32_t         size = 0;

  bool     u16(uint16_t& v) const { if(size!=2) return false; std::memcpy(&v,data,2); return true; }
  uint32_t enumValue() const      { uint32_t v=0; if(size==6) std::memcpy(&v,data+2,4); return v; }
  };

// Scans GENOMFLE data for property blocks (u16 0x1E, u32 count, properties) between [from, to)
// and calls fn for each block. Returns the number of blocks.
size_t scanPropertyBlocks(const std::vector<uint8_t>& d, const std::vector<std::string>& S, size_t from, size_t to,
                          const std::function<void(size_t pos, const std::vector<Property>&)>& fn);

}
