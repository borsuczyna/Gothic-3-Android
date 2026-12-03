#include "viewer.h"

#include <Tempest/Application>
#include <Tempest/Log>
#include <Tempest/RenderState>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "shader.h"

using namespace Tempest;

namespace {
constexpr float kDrawDistance = 60000.f; // game units (cm)
constexpr float kSpeed        = 1500.f;  // units per second at full stick
constexpr float kWalkSpeed    = 330.f;   // the hero, cm per second
constexpr float kRunSpeed     = 700.f;
constexpr float kStepHeight   = 55.f;    // stairs and small stones are walked over
constexpr float kGravity      = 2200.f;
constexpr float kJumpSpeed    = 620.f;
constexpr float kRadius       = 35.f;
constexpr float kEyeHeight    = 165.f;
constexpr float kCamDistance  = 330.f;
constexpr uint32_t kShadowRes  = 2048;
constexpr float kShadowHalf   = 4000.f;  // the shadow map covers 80 x 80 m around the hero
constexpr float kShadowDepth  = 30000.f;
}

Viewer::Viewer(Device& device, World* world, const Float3& start, float startYaw)
  : device(device), world(world), swapchain(device,hwnd()), camPos(start), heroPos(start) {
  yaw     = startYaw;
  heroYaw = startYaw;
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
  auto wfs = device.shader(AppShader::water_frag_sprv.data,AppShader::water_frag_sprv.len);
  psoWater = device.pipeline(Topology::Triangles,sw,vs,wfs);

  RenderState ss;
  ss.setCullFaceMode(RenderState::CullMode::NoCull);
  ss.setZTestMode(RenderState::ZTestMode::Always);
  ss.setZWriteEnabled(false);
  auto svs = device.shader(AppShader::sky_vert_sprv.data,AppShader::sky_vert_sprv.len);
  auto sfs = device.shader(AppShader::sky_frag_sprv.data,AppShader::sky_frag_sprv.len);
  psoSky = device.pipeline(Topology::Triangles,ss,svs,sfs);

  RenderState su = ss;
  su.setBlendSource(RenderState::BlendMode::SrcAlpha);
  su.setBlendDest(RenderState::BlendMode::OneMinusSrcAlpha);
  auto uvs = device.shader(AppShader::ui_vert_sprv.data,AppShader::ui_vert_sprv.len);
  auto ufs = device.shader(AppShader::ui_frag_sprv.data,AppShader::ui_frag_sprv.len);
  psoUi = device.pipeline(Topology::Triangles,su,uvs,ufs);

  // shadow map: ordinary depth (less is closer), no colour
  RenderState sd;
  sd.setCullFaceMode(RenderState::CullMode::NoCull);
  sd.setZTestMode(RenderState::ZTestMode::Less);
  sd.setZWriteEnabled(true);
  auto shfs = device.shader(AppShader::shadow_frag_sprv.data,AppShader::shadow_frag_sprv.len);
  psoShadow = device.pipeline(Topology::Triangles,sd,vs,shfs);
  shadowMap = device.zbuffer(TextureFormat::Depth32F,kShadowRes,kShadowRes);
  for(auto& u:sceneUbo)
    u = device.ubo(SceneUbo{});
  resizeBuffers();
  lastTick = Application::tickCount();
  }

// Colours of the light and the sky through the day: day, sunrise/sunset, night (the moon as light)
Viewer::Light Viewer::lighting() const {
  Light L;
  // the sun goes up in the east (+x) at 6, highest at 12 (from the south), down in the west at 18
  const float a = (hour-6.f)/12.f*3.14159265f;
  L.sun = normalize(Float3{std::cos(a), std::sin(a)*0.95f, 0.35f});
  const float e = L.sun.y;
  auto mix3 = [](float* o, const float* x, const float* y, float t) { for(int i=0;i<3;++i) o[i] = x[i]+(y[i]-x[i])*t; };
  auto sstep = [](float a0, float a1, float x) { float t = std::clamp((x-a0)/(a1-a0),0.f,1.f); return t*t*(3.f-2.f*t); };
  const float daySun[3]  = {1.20f,1.06f,0.88f}, dayAmb[3]  = {0.46f,0.50f,0.56f}, dayHor[3]  = {0.62f,0.72f,0.85f}, dayZen[3]  = {0.24f,0.42f,0.74f};
  const float setSun[3]  = {1.15f,0.60f,0.30f}, setAmb[3]  = {0.34f,0.30f,0.34f}, setHor[3]  = {0.88f,0.58f,0.40f}, setZen[3]  = {0.20f,0.28f,0.50f};
  const float nightSun[3]= {0.20f,0.24f,0.36f}, nightAmb[3]= {0.09f,0.11f,0.17f}, nightHor[3]= {0.07f,0.09f,0.15f}, nightZen[3]= {0.01f,0.02f,0.06f};
  float s1[3],a1[3],h1[3],z1[3];
  const float tDay = sstep(0.02f,0.35f,e);          // sunset -> day
  mix3(s1,setSun,daySun,tDay); mix3(a1,setAmb,dayAmb,tDay); mix3(h1,setHor,dayHor,tDay); mix3(z1,setZen,dayZen,tDay);
  const float tNight = sstep(0.05f,-0.18f,e);       // sunset -> night
  mix3(L.sunColor,s1,nightSun,tNight); mix3(L.ambient,a1,nightAmb,tNight);
  mix3(L.horizon,h1,nightHor,tNight);  mix3(L.zenith,z1,nightZen,tNight);
  L.day   = 1.f-tNight;
  // the light: the sun while it is up, the moon (opposite) once it is down
  L.light = e>-0.02f ? Float3{L.sun.x,std::max(e,0.08f),L.sun.z} : Float3{-L.sun.x,std::max(-e,0.15f),-L.sun.z};
  L.light = normalize(L.light);
  return L;
  }

void Viewer::drawSky(Encoder<CommandBuffer>& enc, float aspect) {
  struct { float right[4], up[4], fwd[4], sun[4], horizon[4], zenith[4], sunColor[4]; } push = {};
  static_assert(sizeof(push)<=128, "push constants");
  const float ty = std::tan(0.5f), tx = ty*aspect;   // vertical field of view: 1 radian (as in render)
  Float3 f = forward();
  Float3 r = normalize(cross(Float3{0,1,0},f));
  Float3 u = cross(f,r);
  push.right[0]=r.x*tx; push.right[1]=r.y*tx; push.right[2]=r.z*tx;
  push.up[0]=u.x*ty;    push.up[1]=u.y*ty;    push.up[2]=u.z*ty;
  push.fwd[0]=f.x;      push.fwd[1]=f.y;      push.fwd[2]=f.z;
  const Light L = lighting();
  push.sun[0]=L.sun.x;  push.sun[1]=L.sun.y;  push.sun[2]=L.sun.z;
  push.sun[3]=clock;    // time: the clouds drift
  for(int i=0; i<3; ++i) { push.horizon[i]=L.horizon[i]; push.zenith[i]=L.zenith[i]; push.sunColor[i]=L.sunColor[i]; }
  push.horizon[3]=L.day;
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
  const float sr = stickRadius();
  bool overshoot = false;
  for(auto& t:touches) {
    if(!t.active || !t.move)
      continue;
    float sx = float(t.x-t.x0)/sr, sy = float(t.y-t.y0)/sr;
    float len = std::sqrt(sx*sx+sy*sy);
    if(len>1.f) {               // past the edge of the stick: run
      speed *= std::min(len,3.f);
      overshoot = len>1.3f;
      sx /= len; sy /= len;
      }
    mx += sx;
    mz -= sy;
    }

  if(walk) {
    tickWalk(dt,mx,mz,runToggle || keys[6] || overshoot);
    return;
    }
  if(runToggle)
    speed *= 4.f;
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
    if(world!=nullptr)
      world->setHero(false,heroPos,heroYaw);
    }
  }

void Viewer::tickWalk(float dt, float mx, float mz, bool run) {
  if(world==nullptr)
    return;
  world->prepareCollision(heroPos);

  if(!placed && world->onLog && Application::tickCount()-lastWalkLog>2000) {
    lastWalkLog = Application::tickCount();
    world->onLog("walk: no ground yet at " + std::to_string(int(heroPos.x)) + "," + std::to_string(int(heroPos.z)) +
                 ", " + std::to_string(world->collisionTriangles()) + " triangles");
    }
  if(!placed) {
    // the first contact: the highest surface under the start point
    float y = 0;
    // the surface just below the point first (the start, or where the free camera was), else the highest one
    if(world->collisionReady() && (world->groundHeight(heroPos.x,heroPos.z,heroPos.y+200.f,y) ||
                                   world->groundHeight(heroPos.x,heroPos.z,heroPos.y+100000.f,y))) {
      heroPos.y = y;
      placed    = true;
      onGround  = true;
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
    Float3       n    = dir*(1.f/len);
    const float  step = (run ? kRunSpeed : kWalkSpeed)*len*dt;
    // walls: rays at the height of the knees and of the chest; only steep surfaces stop the hero (slopes and
    // stairs are walked on), and he slides along them. Surfaces he already stands in (t ~ 0) do not hold him.
    auto wall = [&](const Float3& d, Float3& wn) {
      for(float hgt:{kStepHeight+10.f, 120.f}) {
        float  t = 0;
        Float3 nn;
        if(world->raycast(heroPos+Float3{0,hgt,0},d,step+kRadius,t,&nn) && t>2.f && std::fabs(nn.y)<0.6f) {
          wn = nn;
          return true;
          }
        }
      return false;
      };
    Float3 wn;
    bool   blocked = wall(n,wn);
    if(blocked) {
      Float3 h = normalize(Float3{wn.x,0,wn.z});
      Float3 s = n - h*dot(n,h);
      if(s.length()>0.2f) {
        n = normalize(s);
        blocked = wall(n,wn);
        }
      }
    std::string why = blocked ? "wall" : "";
    if(!blocked) {
      // no ground at all (edge of the loaded world, a hole): stay
      Float3 next = heroPos + n*step;
      float  g = 0;
      if(world->groundHeight(next.x,next.z,next.y+kStepHeight,g))
        heroPos = next;
      else
        why = "no ground";
      }
    if(world->onLog && Application::tickCount()-lastWalkLog>2000) {
      lastWalkLog = Application::tickCount();
      char buf[256];
      std::snprintf(buf,sizeof(buf),"walk: pos %.0f %.0f %.0f, yaw %.2f, input %.2f, ground %d, %zu triangles %s",
                    heroPos.x,heroPos.y,heroPos.z,heroYaw,len,int(onGround),world->collisionTriangles(),why.c_str());
      world->onLog(buf);
      }
    }
  if(placed) {
    float g = 0;
    const bool hasGround = world->groundHeight(heroPos.x,heroPos.z,heroPos.y+kStepHeight,g);
    if(jumpReq && onGround) {
      fallSpeed = -kJumpSpeed;
      onGround  = false;
      }
    jumpReq = false;
    if(onGround && hasGround && g>=heroPos.y-40.f) {
      heroPos.y = g;            // on the ground: follows steps up and slopes down
      fallSpeed = 0;
      } else {
      fallSpeed += kGravity*dt;
      float y = heroPos.y-fallSpeed*dt;
      onGround = false;
      if(hasGround && y<=g && fallSpeed>=0) {
        y = g;
        fallSpeed = 0;
        onGround  = true;
        }
      heroPos.y = y;
      if(!hasGround)
        fallSpeed = 0;          // nothing below (not loaded yet): hold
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

void Viewer::drawShadows(Encoder<CommandBuffer>& enc, SceneUbo& s) {
  const Light  L   = lighting();
  const Float3 sun = L.light;                              // the sun, or the moon at night
  // centre: a bit ahead of the camera, so what is in front of it is covered
  const Float3 f = forward();
  Float3 c = (walk && placed) ? heroPos : camPos;
  c = c + normalize(Float3{f.x,0,f.z})*(kShadowHalf*0.5f);
  // rotation of the light; the centre snapped to whole texels, so the shadows do not shimmer when moving
  Mat4 rot = Mat4::lookTo(Float3{0,0,0},sun*-1.f,Float3{0,0,1});
  Float3 lc = rot.transformPoint(c);
  const float texel = 2.f*kShadowHalf/float(kShadowRes);
  lc.x = std::floor(lc.x/texel)*texel;
  lc.y = std::floor(lc.y/texel)*texel;
  Mat4 ortho;
  std::memset(ortho.m,0,sizeof(ortho.m));
  ortho.m[0]  = 1.f/kShadowHalf;
  ortho.m[5]  = 1.f/kShadowHalf;
  ortho.m[10] = 1.f/(2.f*kShadowDepth);
  ortho.m[12] = -lc.x/kShadowHalf;
  ortho.m[13] = -lc.y/kShadowHalf;
  ortho.m[14] = -(lc.z-kShadowDepth)/(2.f*kShadowDepth);
  ortho.m[15] = 1.f;
  Mat4 lvp = rot*ortho;
  std::memcpy(s.shadowVP,lvp.m,64);
  s.sun[0] = sun.x; s.sun[1] = sun.y; s.sun[2] = sun.z;
  for(int i=0; i<3; ++i) {
    s.sunColor[i] = L.sunColor[i]; s.ambient[i] = L.ambient[i]; s.horizon[i] = L.horizon[i]; s.zenith[i] = L.zenith[i];
    }
  s.horizon[3] = L.day;
  s.camera[0] = camPos.x; s.camera[1] = camPos.y; s.camera[2] = camPos.z;
  s.params[0] = clock;
  s.params[1] = world!=nullptr ? 1.f : 0.f;
  s.params[2] = texel;
  s.params[3] = kDrawDistance*1.5f;   // far plane (shader/water.frag)
  s.camera[3] = 20.f;                 // near plane
  enc.setFramebuffer({},{shadowMap,1.f,Tempest::Preserve});
  if(world!=nullptr)
    world->drawShadow(enc,psoShadow,lvp,c,kShadowHalf*1.5f,*shadowUbo);
  }

void Viewer::render() {
  try {
    const uint64_t now = Application::tickCount();
    const float    dt  = std::clamp(float(now-lastTick)/1000.f,0.f,0.1f);
    lastTick = now;
    tick(dt);
    clock += dt;
    // one hour of the game per real minute; the clock button runs it 60 times faster while held
    bool fast = false;
    for(auto& t:touches) fast |= (t.active && t.button==BtnTime);
    hour = std::fmod(hour + dt*(fast ? 1.f : 1.f/60.f), 24.f);
    ++fpsFrames;
    fpsTime += dt;
    if(fpsTime>=0.5f) {
      fps = float(fpsFrames)/fpsTime;
      fpsFrames = 0; fpsTime = 0;
      }
    if(world!=nullptr && world->onLog && now-lastFpsLog>10000) {
      lastFpsLog = now;
      char buf[96];
      std::snprintf(buf,sizeof(buf),"fps %.0f, hour %.1f, drawn %zu",fps,hour,world->stats().drawn);
      world->onLog(buf);
      }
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
    SceneUbo scene = {};
    shadowUbo = &sceneUbo[frame];
    drawShadows(enc,scene);
    sceneUbo[frame].update(&scene);
    // red screen: the game data was not found or could not be read (see log.txt)
    const Light Lc = lighting();
    const Vec4 clear = world!=nullptr ? Vec4(Lc.horizon[0],Lc.horizon[1],Lc.horizon[2],1) : Vec4(0.6f,0.1f,0.1f,1);
    enc.setFramebuffer({{swapchain[swapchain.currentImage()],clear,Tempest::Preserve}},
                       {zbuffer,0.f,Tempest::Preserve});
    drawSky(enc,aspect);
    if(world!=nullptr)
      world->draw(enc,pso,psoWater,vp,camPos,kDrawDistance,sceneUbo[frame],shadowMap,nullptr);
    // the water reads the depth of the solid world: how deep it is, where the shore is
    enc.setFramebuffer({{swapchain[swapchain.currentImage()],Tempest::Preserve,Tempest::Preserve}},
                       {zbufferWater,0.f,Tempest::Discard});
    if(world!=nullptr)
      world->draw(enc,pso,psoWater,vp,camPos,kDrawDistance,sceneUbo[frame],shadowMap,&zbuffer);
    drawControls(enc);
    }
    fence = device.submit(cmd);
    device.present(swapchain);
    frame = uint8_t((frame+1)%MaxFramesInFlight);
    }
  catch(const SwapchainSuboptimal&) {
    device.waitIdle();
    swapchain.reset();
    resizeBuffers();
    }
  }

void Viewer::screenshot(const std::string& file, int width, int height, const Float3& pos, float y, float p) {
  camPos = pos; yaw = y; pitch = p;
  walk = false;
  if(world!=nullptr)
    world->loadAll(camPos);
  auto color = device.attachment(TextureFormat::RGBA8,uint32_t(width),uint32_t(height));
  auto depth  = device.zbuffer(TextureFormat::Depth32F,uint32_t(width),uint32_t(height));
  auto depthW = device.zbuffer(TextureFormat::Depth32F,uint32_t(width),uint32_t(height));
  const float aspect = float(width)/float(height);
  Mat4 vp = Mat4::lookTo(camPos,forward(),Float3{0,1,0})*Mat4::perspective(1.0f,aspect,20.f,kDrawDistance*1.5f);
  CommandBuffer cmd;
  {
  auto enc = cmd.startEncoding(device);
  SceneUbo scene = {};
  shadowUbo = &sceneUbo[0];
  drawShadows(enc,scene);
  sceneUbo[0].update(&scene);
  enc.setFramebuffer({{color,Vec4(0.62f,0.72f,0.85f,1),Tempest::Preserve}},{depth,0.f,Tempest::Preserve});
  drawSky(enc,aspect);
  if(world!=nullptr)
    world->draw(enc,pso,psoWater,vp,camPos,kDrawDistance,sceneUbo[0],shadowMap,nullptr);
  enc.setFramebuffer({{color,Tempest::Preserve,Tempest::Preserve}},{depthW,0.f,Tempest::Discard});
  if(world!=nullptr)
    world->draw(enc,pso,psoWater,vp,camPos,kDrawDistance,sceneUbo[0],shadowMap,&depth);
  }
  device.submit(cmd).wait();
  device.readPixels(color).save(file.c_str());
  }

void Viewer::resizeBuffers() {
  zbuffer      = device.zbuffer(TextureFormat::Depth32F,uint32_t(std::max(1,w())),uint32_t(std::max(1,h())));
  zbufferWater = device.zbuffer(TextureFormat::Depth32F,uint32_t(std::max(1,w())),uint32_t(std::max(1,h())));
  }

void Viewer::resizeEvent(SizeEvent& e) {
  device.waitIdle();
  swapchain.reset();
  resizeBuffers();
  Window::resizeEvent(e);
  }

float Viewer::stickRadius() const {
  return float(std::min(w(),h()))*0.13f;
  }

Float3 Viewer::stickHome() const {
  const float r = stickRadius();
  return { r*1.9f, float(h())-r*1.9f, 0 };
  }

Float3 Viewer::buttonPos(int b) const {
  const float r = float(std::min(w(),h()))*0.075f;
  const float W = float(w()), H = float(h());
  switch(b) {
    case BtnJump: return { W-r*1.7f, H-r*1.7f, r };
    case BtnRun:  return { W-r*1.7f, H-r*4.4f, r };
    case BtnMode: return { W-r*4.4f, H-r*1.7f, r };
    case BtnTime: return { W-r*4.4f, H-r*4.4f, r };
    }
  return {};
  }

int Viewer::buttonAt(int x, int y) const {
  for(int b=0; b<BtnCount; ++b) {
    Float3 p = buttonPos(b);
    const float dx = float(x)-p.x, dy = float(y)-p.y;
    if(dx*dx+dy*dy<=p.z*p.z*1.3f)
      return b;
    }
  return BtnNone;
  }

void Viewer::drawControls(Encoder<CommandBuffer>& enc) {
  struct { float rect[4], screen[4], color[4]; } push = {};
  push.screen[0] = float(std::max(1,w()));
  push.screen[1] = float(std::max(1,h()));
  enc.setPipeline(psoUi);
  auto item = [&](float x, float y, float r, int kind, bool active, float alpha) {
    push.rect[0] = x; push.rect[1] = y; push.rect[2] = r; push.rect[3] = float(kind);
    push.screen[2] = active ? 1.f : 0.f;
    push.color[0] = 0.92f; push.color[1] = 0.88f; push.color[2] = 0.80f; push.color[3] = alpha;
    enc.setPushData(push);
    enc.draw(nullptr,0,6);
    };
  // the stick: where the finger went down, at rest in its corner
  const float sr = stickRadius();
  Float3 base = stickHome(), knob = base;
  for(auto& t:touches)
    if(t.active && t.move) {
      base = {float(t.x0),float(t.y0),0};
      float dx = float(t.x-t.x0), dy = float(t.y-t.y0);
      float l  = std::sqrt(dx*dx+dy*dy);
      if(l>sr) { dx *= sr/l; dy *= sr/l; }
      knob = {base.x+dx,base.y+dy,0};
      break;
      }
  item(base.x,base.y,sr,0,false,0.55f);
  item(knob.x,knob.y,sr*0.42f,1,false,0.75f);
  for(int b=0; b<BtnCount; ++b) {
    if(b==BtnJump && !walk)
      continue;
    Float3 p = buttonPos(b);
    bool pressed = false;
    for(auto& t:touches)
      pressed |= (t.active && t.button==b);
    const bool on = pressed || (b==BtnRun && runToggle) || (b==BtnMode && !walk);
    item(p.x,p.y,p.z,2+b,on,0.9f);
    }
  // frames per second, top left, and the hour
  {
    const float ds = float(std::min(w(),h()))*0.022f;
    auto number = [&](int v, int digits, float x, float y) {
      for(int k=digits-1; k>=0; --k) {
        item(x+float(k)*ds*1.3f,y,ds,20+v%10,false,0.9f);
        v /= 10;
        }
      };
    number(std::clamp(int(fps+0.5f),0,999),3,ds*2.f,ds*2.f);
    number(int(hour)*100+int((hour-std::floor(hour))*60.f),4,ds*2.f,ds*4.6f);
  }
  }

void Viewer::pointer(const MouseEvent& e, bool down, bool up) {
  const size_t id = size_t(std::clamp(e.mouseID,0,int(touches.size())-1));
  auto& t = touches[id];
  if(down) {
    t.active = true;
    t.button = buttonAt(e.x,e.y);
    t.move   = false;
    if(t.button==BtnJump) {
      jumpReq = true;
      } else if(t.button==BtnRun) {
      runToggle = !runToggle;
      } else if(t.button==BtnMode) {
      setWalk(!walk);
      } else if(t.button==BtnTime) {
      // held: the time runs fast (see render)
      } else {
      t.move = e.x < w()/2;
      }
    t.x = e.x;
    t.y = e.y;
    t.x0 = t.x;
    t.y0 = t.y;
    if(t.move) {
      // close to the stick at rest: it starts from its centre, elsewhere where the finger is
      Float3 home = stickHome();
      const float dx = float(e.x)-home.x, dy = float(e.y)-home.y;
      if(dx*dx+dy*dy < stickRadius()*stickRadius()*2.5f) {
        t.x0 = int(home.x);
        t.y0 = int(home.y);
        }
      }
    return;
    }
  if(!t.active)
    return;
  if(!t.move && t.button<0) {
    const float sens = 3.0f/float(std::max(1,std::min(w(),h())));
    yaw   += float(e.x-t.x)*sens;
    pitch -= float(e.y-t.y)*sens;
    pitch  = walk ? std::clamp(pitch,-1.2f,0.7f) : std::clamp(pitch,-1.5f,1.5f);
    }
  t.x = e.x;
  t.y = e.y;
  if(up) {
    t.active = false;
    t.button = -1;
    t.move   = false;
    }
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
    case Event::K_Space: return 8;
    default: return -1;
    }
  }

void Viewer::keyDownEvent(KeyEvent& e) {
  if(int i=keyIndex(e.key); i>=0) {
    if(i==7 && !keys[7])
      setWalk(!walk);
    if(i==8)
      jumpReq = true;
    keys[i] = true;
    }
  }
void Viewer::keyUpEvent  (KeyEvent& e) { if(int i=keyIndex(e.key); i>=0) keys[i] = false; }
