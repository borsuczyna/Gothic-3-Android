#include "combat/hit_detection.h"

#include <algorithm>

using namespace combat;

float combat::segmentDistance(const Vec3& p1, const Vec3& q1, const Vec3& p2, const Vec3& q2, Vec3* c1, Vec3* c2) {
  // closest points of two segments (Ericson, Real-Time Collision Detection 5.1.9)
  const Vec3 d1 = q1-p1, d2 = q2-p2, r = p1-p2;
  const float a = dot(d1,d1), e = dot(d2,d2), f = dot(d2,r);
  float s = 0, t = 0;
  if(a<=1e-6f && e<=1e-6f) { s = t = 0; }
  else if(a<=1e-6f)        { s = 0; t = std::clamp(f/e,0.f,1.f); }
  else {
    const float c = dot(d1,r);
    if(e<=1e-6f) { t = 0; s = std::clamp(-c/a,0.f,1.f); }
    else {
      const float b = dot(d1,d2), den = a*e-b*b;
      s = den>1e-6f ? std::clamp((b*f-c*e)/den,0.f,1.f) : 0.f;
      t = (b*s+f)/e;
      if(t<0)      { t = 0; s = std::clamp(-c/a,0.f,1.f); }
      else if(t>1) { t = 1; s = std::clamp((b-c)/a,0.f,1.f); }
      }
    }
  const Vec3 x1 = p1+d1*s, x2 = p2+d2*t;
  if(c1) *c1 = x1;
  if(c2) *c2 = x2;
  return length(x1-x2);
  }

bool combat::inReachAndArc(const Vec3& from, float yaw, float reach, float arc, const Capsule& target) {
  const Vec3 d = flat(target.feet-from);
  const float dist = length(d);
  if(dist-target.radius>reach) return false;
  if(dist<1.f) return true;                         // inside each other: it reaches
  const float c = dot(d*(1.f/dist),forwardOf(yaw));
  // the arc widened by the size of the target at its distance (a big body is met at its edge)
  const float widen = std::atan2(target.radius,dist);
  return c>=std::cos(std::min(3.1416f,arc+widen));
  }

bool combat::bladeMeets(const Vec3& a0, const Vec3& b0, const Vec3& a1, const Vec3& b1, float bladeRadius,
                        const Capsule& target, Vec3& point, int substeps) {
  const float distance = std::max(length(a1-a0),length(b1-b0));
  const float spacing = std::max(1.f,target.radius+bladeRadius);
  if(!std::isfinite(distance)) return false;
  const int n = std::clamp(std::max(substeps,int(std::ceil(std::min(distance/spacing,64.f)))),1,64);
  for(int i=0; i<=n; ++i) {
    const float u = float(i)/float(n);
    const Vec3 a = a0+(a1-a0)*u, b = b0+(b1-b0)*u;
    Vec3 cb, cc;
    const float d = segmentDistance(a,b,target.a(),target.b(),&cb,&cc);
    if(d<=target.radius+bladeRadius) { point = cb; return true; }
    }
  return false;
  }
