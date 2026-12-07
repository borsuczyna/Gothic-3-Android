#pragma once

#include <cmath>
#include <cstring>

// Small math for the viewer. Matrices are row-major and used with row vectors (p' = p * M),
// the same convention as the matrices stored in the game files. Uploaded unchanged, GLSL reads
// them as the transposed column-major matrix, so "M * vec4(p,1)" in a shader gives the same result.
struct Float3 {
  float x=0, y=0, z=0;
  Float3 operator+(const Float3& o) const { return {x+o.x, y+o.y, z+o.z}; }
  Float3 operator-(const Float3& o) const { return {x-o.x, y-o.y, z-o.z}; }
  Float3 operator*(float s)       const { return {x*s, y*s, z*s}; }
  float length() const { return std::sqrt(x*x+y*y+z*z); }
  };

inline float dot  (const Float3& a, const Float3& b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline Float3  cross(const Float3& a, const Float3& b) { return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x}; }
inline Float3  normalize(const Float3& a) { float l = a.length(); return l>0 ? a*(1.f/l) : a; }

struct Mat4 {
  float m[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

  static Mat4 fromRaw(const float* v) { Mat4 r; std::memcpy(r.m,v,64); return r; }

  Mat4 operator*(const Mat4& b) const {
    Mat4 r;
    for(int i=0; i<4; ++i)
      for(int j=0; j<4; ++j) {
        float s = 0;
        for(int k=0; k<4; ++k)
          s += m[i*4+k]*b.m[k*4+j];
        r.m[i*4+j] = s;
        }
    return r;
    }

  Float3 transformPoint(const Float3& p) const {
    return { p.x*m[0]+p.y*m[4]+p.z*m[8]+m[12],
             p.x*m[1]+p.y*m[5]+p.z*m[9]+m[13],
             p.x*m[2]+p.y*m[6]+p.z*m[10]+m[14] };
    }

  float maxScale() const {
    float s = 0;
    for(int r=0; r<3; ++r)
      s = std::fmax(s,std::sqrt(m[r*4]*m[r*4]+m[r*4+1]*m[r*4+1]+m[r*4+2]*m[r*4+2]));
    return s;
    }

  // left-handed view: x right, y up, z forward (as in the game)
  static Mat4 lookTo(const Float3& eye, const Float3& fwd, const Float3& upHint) {
    Float3 f = normalize(fwd);
    Float3 r = normalize(cross(upHint,f));
    Float3 u = cross(f,r);
    Mat4 v;
    v.m[0]=r.x; v.m[1]=u.x; v.m[2] =f.x; v.m[3] =0;
    v.m[4]=r.y; v.m[5]=u.y; v.m[6] =f.y; v.m[7] =0;
    v.m[8]=r.z; v.m[9]=u.z; v.m[10]=f.z; v.m[11]=0;
    v.m[12]=-dot(eye,r); v.m[13]=-dot(eye,u); v.m[14]=-dot(eye,f); v.m[15]=1;
    return v;
    }

  // Vulkan clip space (y down), reversed depth: near -> 1, far -> 0
  static Mat4 perspective(float fovY, float aspect, float zn, float zf) {
    const float ys = 1.f/std::tan(fovY*0.5f);
    const float xs = ys/aspect;
    Mat4 p;
    std::memset(p.m,0,sizeof(p.m));
    p.m[0]  = xs;
    p.m[5]  = -ys;
    p.m[10] = -zn/(zf-zn);
    p.m[11] = 1;
    p.m[14] = zn*zf/(zf-zn);
    return p;
    }
  };

inline Mat4 rotateAroundPointZ(const Mat4& transform, const Float3& pivot, float angle) {
  const float c = std::cos(angle), s = std::sin(angle);
  Mat4 rotation;
  rotation.m[0] = c;  rotation.m[1] = s;
  rotation.m[4] = -s; rotation.m[5] = c;
  Mat4 toOrigin, toPivot;
  toOrigin.m[12] = -pivot.x; toOrigin.m[13] = -pivot.y; toOrigin.m[14] = -pivot.z;
  toPivot.m[12] = pivot.x; toPivot.m[13] = pivot.y; toPivot.m[14] = pivot.z;
  return transform*toOrigin*rotation*toPivot;
  }
