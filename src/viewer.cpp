#include "viewer.h"

#include <Tempest/Application>
#include <Tempest/Log>
#include <Tempest/RenderState>

#include <algorithm>
#include <cmath>

#include "shader.h"

using namespace Tempest;

namespace {
constexpr float kDrawDistance = 60000.f; // game units (cm)
constexpr float kSpeed        = 1500.f;  // units per second at full stick
constexpr float kWalkSpeed    = 330.f;   // the hero, cm per second
constexpr float kRunSpeed     = 700.f;
constexpr float kStepHeight   = 55.f;    // stairs and small stones are walked over
constexpr float kGravity      = 2200.f;
constexpr float kRadius       = 35.f;
constexpr float kEyeHeight    = 165.f;
constexpr float kCamDistance  = 330.f;
}

Viewer::Viewer(Device& device, World* world, const Float3& start)
  : device(device), world(world), swapchain(device,hwnd()), camPos(start), heroPos(start) {
  RenderState st;
  st.setCullFaceMode(RenderState::CullMode::NoCull);
  st.setZTestMode(RenderState::ZTestMode::Greater);   // reversed depth
  st.setZWriteEnabled(true);
  auto vs = device.shader(AppShader::mesh_vert_sprv.data,AppShader::mesh_vert_sprv.len);
  auto fs = device.shader(AppShader::mesh_frag_sprv.data,AppShader::mesh_frag_sprv.len);
  pso = device.pipeline(Topology::Triangles,st,vs,fs);
  // water: translucent, tested against the depth but not written
  RenderState sw = st;
  // depth is written: where several water surfaces lie on top of each other only the first one is drawn
  sw.setZWriteEnabled(true);
  sw.setBlendSource(RenderState::BlendMode::SrcAlpha);
  sw.setBlendDest(RenderState::BlendMode::OneMinusSrcAlpha);
  psoWater = device.pipeline(Topology::Triangles,sw,vs,fs);

  RenderState ss;
  ss.setCullFaceMode(RenderState::CullMode::NoCull);
  ss.setZTestMode(RenderState::ZTestMode::Always);
  ss.setZWriteEnabled(false);
  auto svs = device.shader(AppShader::sky_vert_sprv.data,AppShader::sky_vert_sprv.len);
  auto sfs = device.shader(AppShader::sky_frag_sprv.data,AppShader::sky_frag_sprv.len);
  psoSky = device.pipeline(Topology::Triangles,ss,svs,sfs);
  zbuffer = device.zbuffer(TextureFormat::Depth32F,uint32_t(std::max(1,w())),uint32_t(std::max(1,h())));
  lastTick = Application::tickCount();
  }

void Viewer::drawSky(Encoder<CommandBuffer>& enc, float aspect) {
  struct { float right[4], up[4], fwd[4], sun[4]; } push = {};
  const float ty = std::tan(0.5f), tx = ty*aspect;   // vertical field of view: 1 radian (as in render)
  Float3 f = forward();
  Float3 r = normalize(cross(Float3{0,1,0},f));
  Float3 u = cross(f,r);
  push.right[0]=r.x*tx; push.right[1]=r.y*tx; push.right[2]=r.z*tx;
  push.up[0]=u.x*ty;    push.up[1]=u.y*ty;    push.up[2]=u.z*ty;
  push.fwd[0]=f.x;      push.fwd[1]=f.y;      push.fwd[2]=f.z;
  push.sun[0]=0.4f;     push.sun[1]=0.8f;     push.sun[2]=0.3f;  // the sun of shader/mesh.frag
  enc.setPipeline(psoSky);
  enc.setPushData(push);
  enc.draw(nullptr,0,3);
  }

Viewer::~Viewer() {
  device.waitIdle();
  }

Float3 Viewer::forward() const {
  return { std::sin(yaw)*std::cos(pitch), std::sin(pitch), std::cos(yaw)*std::cos(pitch) };
  }

void Viewer::tick(float dt) {
  Float3 f = forward();
  Float3 flat = normalize(Float3{f.x,0,f.z});
  Float3 right{flat.z,0,-flat.x};
  float mx = 0, mz = 0, my = 0;

  // keyboard (desktop)
  if(keys[0]) mz += 1;
  if(keys[1]) mz -= 1;
  if(keys[2]) mx -= 1;
  if(keys[3]) mx += 1;
  if(keys[4]) my -= 1;
  if(keys[5]) my += 1;
  float speed = kSpeed*(keys[6] ? 4.f : 1.f);

  // touch / mouse
  const float stickRadius = float(std::min(w(),h()))*0.15f;
  for(auto& t:touches) {
    if(!t.active || !t.move)
      continue;
    float sx = float(t.x-t.x0)/stickRadius, sy = float(t.y-t.y0)/stickRadius;
    float len = std::sqrt(sx*sx+sy*sy);
    if(len>1.f) {               // past the edge of the stick: run
      speed *= std::min(len,3.f);
      sx /= len; sy /= len;
      }
    mx += sx;
    mz -= sy;
    }

  if(walk) {
    tickWalk(dt,mx,mz,speed>kSpeed*1.2f);
    return;
    }
  Float3 move = f*mz + right*mx + Float3{0,1,0}*my;
  camPos = camPos + move*(speed*dt);
  }

void Viewer::setWalk(bool on) {
  walk = on;
  if(on) {
    // land where the free camera is
    heroPos   = camPos;
    placed    = false;
    fallSpeed = 0;
    pitch     = -0.25f;
    }
  else {
    pitch = std::clamp(pitch,-1.5f,1.5f);
    }
  }

void Viewer::tickWalk(float dt, float mx, float mz, bool run) {
  if(world==nullptr)
    return;
  world->prepareCollision(heroPos);

  if(!placed) {
    // the first contact: the highest surface under the start point
    float y = 0;
    if(world->collisionReady() && world->groundHeight(heroPos.x,heroPos.z,heroPos.y+100000.f,y)) {
      heroPos.y = y;
      placed    = true;
      }
    }

  const Float3 f     = forward();
  const Float3 flat  = normalize(Float3{f.x,0,f.z});
  const Float3 right{flat.z,0,-flat.x};
  Float3 dir = flat*mz + right*mx;
  float  len = dir.length();
  if(len>1.f) { dir = dir*(1.f/len); len = 1.f; }
  if(placed && len>0.05f) {
    heroYaw = std::atan2(dir.x,dir.z);
    const Float3 n    = dir*(1.f/len);
    const float  step = (run ? kRunSpeed : kWalkSpeed)*len*dt;
    // walls: a ray at the height of the knees and one at the chest
    float  t   = 0;
    bool   blocked = false;
    for(float h:{kStepHeight+10.f, 120.f})
      if(world->raycast(heroPos+Float3{0,h,0},n,step+kRadius,t)) { blocked = true; break; }
    if(!blocked) {
      // no ground at all (edge of the loaded world, a hole): stay
      Float3 next = heroPos + n*step;
      float  g = 0;
      if(world->groundHeight(next.x,next.z,next.y+kStepHeight,g))
        heroPos = next;
      }
    }
  if(placed) {
    float g = 0;
    if(world->groundHeight(heroPos.x,heroPos.z,heroPos.y+kStepHeight,g)) {
      if(g>=heroPos.y-2.f) {
        heroPos.y = g;          // on the ground or a step up
        fallSpeed = 0;
        } else {
        fallSpeed += kGravity*dt;
        heroPos.y  = std::max(g,heroPos.y-fallSpeed*dt);
        if(heroPos.y<=g) fallSpeed = 0;
        }
      }
    }

  // camera behind the hero, pulled in front of walls and rocks
  const Float3 target = heroPos + Float3{0,kEyeHeight,0};
  float dist = kCamDistance;
  float t = 0;
  if(world->raycast(target,f*-1.f,kCamDistance+20.f,t))
    dist = std::max(40.f,t-20.f);
  camPos = target - f*dist;
  world->setHero(true,heroPos,heroYaw);
  }

void Viewer::render() {
  try {
    const uint64_t now = Application::tickCount();
    const float    dt  = std::clamp(float(now-lastTick)/1000.f,0.f,0.1f);
    lastTick = now;
    tick(dt);
    if(world!=nullptr)
      world->update(camPos);   // streaming: at most one cell per frame

    auto& fence = fences[frame];
    auto& cmd   = commands[frame];
    fence.wait();

    const float aspect = float(std::max(1,w()))/float(std::max(1,h()));
    Mat4 view = Mat4::lookTo(camPos,forward(),Float3{0,1,0});
    Mat4 proj = Mat4::perspective(1.0f,aspect,20.f,kDrawDistance*1.5f);
    Mat4 vp   = view*proj;

    {
    auto enc = cmd.startEncoding(device);
    // red screen: the game data was not found or could not be read (see log.txt)
    const Vec4 clear = world!=nullptr ? Vec4(0.62f,0.72f,0.85f,1) : Vec4(0.6f,0.1f,0.1f,1);
    enc.setFramebuffer({{swapchain[swapchain.currentImage()],clear,Tempest::Preserve}},
                       {zbuffer,0.f,Tempest::Discard});
    drawSky(enc,aspect);
    if(world!=nullptr)
      world->draw(enc,pso,psoWater,vp,camPos,kDrawDistance);
    }
    fence = device.submit(cmd);
    device.present(swapchain);
    frame = uint8_t((frame+1)%MaxFramesInFlight);
    }
  catch(const SwapchainSuboptimal&) {
    device.waitIdle();
    swapchain.reset();
    zbuffer = device.zbuffer(TextureFormat::Depth32F,uint32_t(std::max(1,w())),uint32_t(std::max(1,h())));
    }
  }

void Viewer::screenshot(const std::string& file, int width, int height, const Float3& pos, float y, float p) {
  camPos = pos; yaw = y; pitch = p;
  walk = false;
  if(world!=nullptr)
    world->loadAll(camPos);
  auto color = device.attachment(TextureFormat::RGBA8,uint32_t(width),uint32_t(height));
  auto depth = device.zbuffer(TextureFormat::Depth32F,uint32_t(width),uint32_t(height));
  const float aspect = float(width)/float(height);
  Mat4 vp = Mat4::lookTo(camPos,forward(),Float3{0,1,0})*Mat4::perspective(1.0f,aspect,20.f,kDrawDistance*1.5f);
  CommandBuffer cmd;
  {
  auto enc = cmd.startEncoding(device);
  enc.setFramebuffer({{color,Vec4(0.62f,0.72f,0.85f,1),Tempest::Preserve}},{depth,0.f,Tempest::Discard});
  drawSky(enc,aspect);
  if(world!=nullptr)
    world->draw(enc,pso,psoWater,vp,camPos,kDrawDistance);
  }
  device.submit(cmd).wait();
  device.readPixels(color).save(file.c_str());
  }

void Viewer::resizeEvent(SizeEvent& e) {
  device.waitIdle();
  swapchain.reset();
  zbuffer = device.zbuffer(TextureFormat::Depth32F,uint32_t(std::max(1,w())),uint32_t(std::max(1,h())));
  Window::resizeEvent(e);
  }

void Viewer::pointer(const MouseEvent& e, bool down, bool up) {
  const size_t id = size_t(std::clamp(e.mouseID,0,int(touches.size())-1));
  auto& t = touches[id];
  if(down) {
    // double tap on the right half: walk <-> fly
    if(e.x>=w()/2) {
      const uint64_t now = Application::tickCount();
      if(now-lastTap<300) {
        setWalk(!walk);
        lastTap = 0;
        } else {
        lastTap = now;
        }
      }
    t.active = true;
    t.move   = e.x < w()/2;
    t.x0 = t.x = e.x;
    t.y0 = t.y = e.y;
    return;
    }
  if(!t.active)
    return;
  if(!t.move) {
    const float sens = 3.0f/float(std::max(1,std::min(w(),h())));
    yaw   += float(e.x-t.x)*sens;
    pitch -= float(e.y-t.y)*sens;
    pitch  = walk ? std::clamp(pitch,-1.2f,0.7f) : std::clamp(pitch,-1.5f,1.5f);
    }
  t.x = e.x;
  t.y = e.y;
  if(up)
    t.active = false;
  }

void Viewer::mouseDownEvent(MouseEvent& e) { pointer(e,true,false); }
void Viewer::mouseDragEvent(MouseEvent& e) { pointer(e,false,false); }
void Viewer::mouseMoveEvent(MouseEvent& e) { pointer(e,false,false); }
void Viewer::mouseUpEvent  (MouseEvent& e) { pointer(e,false,true); }

static int keyIndex(Event::KeyType k) {
  switch(k) {
    case Event::K_W: return 0;
    case Event::K_S: return 1;
    case Event::K_A: return 2;
    case Event::K_D: return 3;
    case Event::K_Q: return 4;
    case Event::K_E: return 5;
    case Event::K_LShift: return 6;
    case Event::K_F: return 7;
    default: return -1;
    }
  }

void Viewer::keyDownEvent(KeyEvent& e) {
  if(int i=keyIndex(e.key); i>=0) {
    if(i==7 && !keys[7])
      setWalk(!walk);
    keys[i] = true;
    }
  }
void Viewer::keyUpEvent  (KeyEvent& e) { if(int i=keyIndex(e.key); i>=0) keys[i] = false; }
