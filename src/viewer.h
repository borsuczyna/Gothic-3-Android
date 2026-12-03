#pragma once

#include <Tempest/CommandBuffer>
#include <Tempest/Device>
#include <Tempest/Event>
#include <Tempest/Fence>
#include <Tempest/RenderPipeline>
#include <Tempest/Swapchain>
#include <Tempest/Window>
#include <Tempest/ZBuffer>

#include <array>
#include <memory>
#include <string>

#include "mat.h"
#include "world.h"

// Free camera over the loaded world. Touch: left half of the screen moves (virtual stick),
// right half looks around. Desktop: the same with the mouse, plus W/A/S/D, Q/E and Shift.
class Viewer final : public Tempest::Window {
  public:
    Viewer(Tempest::Device& device, World* world, const Float3& start, float startYaw = 0);
    ~Viewer() override;

    // Renders one frame from the given camera into a PNG file (for tests and bug reports).
    void screenshot(const std::string& file, int width, int height, const Float3& pos, float yaw, float pitch);

  private:
    void render() override;
    void resizeEvent   (Tempest::SizeEvent&  e) override;
    void mouseDownEvent(Tempest::MouseEvent& e) override;
    void mouseDragEvent(Tempest::MouseEvent& e) override;
    void mouseMoveEvent(Tempest::MouseEvent& e) override;
    void mouseUpEvent  (Tempest::MouseEvent& e) override;
    void keyDownEvent  (Tempest::KeyEvent&   e) override;
    void keyUpEvent    (Tempest::KeyEvent&   e) override;

    void pointer(const Tempest::MouseEvent& e, bool down, bool up);
    void tick(float dt);
    void tickWalk(float dt, float mx, float mz, bool run);
    void setWalk(bool on);
    Float3 forward() const;

    static constexpr int MaxFramesInFlight = 2;

    Tempest::Device&         device;
    World*                   world;
    Tempest::Swapchain       swapchain;
    Tempest::ZBuffer         zbuffer;
    Tempest::ZBuffer         zbufferWater;   // depth of the water surfaces only (the solid depth is read)
    void                     resizeBuffers();
    Tempest::RenderPipeline  pso;
    Tempest::RenderPipeline  psoWater;
    Tempest::RenderPipeline  psoSky;
    Tempest::RenderPipeline  psoUi;
    Tempest::RenderPipeline  psoShadow;
    Tempest::ZBuffer         shadowMap;
    std::array<Tempest::UniformBuffer<SceneUbo>,MaxFramesInFlight> sceneUbo;
    float                    clock = 0;   // seconds, for the waves
    float                    hour  = 9.f; // time of day (0..24): one hour of the game per minute
    float                    fps = 0, fpsTime = 0;
    int                      fpsFrames = 0;
    uint64_t                 lastFpsLog = 0;
    struct Light {
      Float3 sun, light;        // direction to the sun; to the light (the sun, or the moon at night)
      float  sunColor[3], ambient[3], horizon[3], zenith[3];
      float  day = 1;
      };
    Light                    lighting() const;
    // the shadow pass around the hero (walking) or the camera; fills the matrix and the camera of 'scene'
    void drawShadows(Tempest::Encoder<Tempest::CommandBuffer>& enc, SceneUbo& scene);
    const Tempest::UniformBuffer<SceneUbo>* shadowUbo = nullptr;   // the buffer of the frame being recorded

    void drawSky(Tempest::Encoder<Tempest::CommandBuffer>& enc, float aspect);
    void drawControls(Tempest::Encoder<Tempest::CommandBuffer>& enc);

    // touch controls (as in OpenGothic): a stick at the bottom left, buttons at the bottom right
    enum Button { BtnNone=-1, BtnJump=0, BtnRun=1, BtnMode=2, BtnTime=3, BtnCount=4 };
    float  stickRadius() const;
    Float3 stickHome() const;                 // x, y: centre of the stick at rest
    Float3 buttonPos(int b) const;            // x, y: centre, z: radius
    int    buttonAt(int x, int y) const;
    std::array<Tempest::CommandBuffer,MaxFramesInFlight> commands;
    std::array<Tempest::Fence,MaxFramesInFlight>         fences;
    uint8_t                  frame = 0;

    Float3     camPos;
    float    yaw = 0, pitch = -0.15f;

    // walking: the hero on the ground, the camera behind him; flying: the free camera
    bool     walk      = true;
    bool     placed    = false;   // the hero stands on the ground found by the collision
    Float3   heroPos;             // feet
    float    heroYaw   = 0;
    float    fallSpeed = 0;       // > 0: down
    bool     onGround  = false;
    bool     runToggle = false;   // the run button
    bool     jumpReq   = false;
    uint64_t lastWalkLog = 0;
    uint64_t lastTick = 0;

    struct Touch {
      bool  active = false;
      bool  move   = false;  // left half: movement stick, right half: look
      int   button = -1;     // pressed a button
      int   x0 = 0, y0 = 0, x = 0, y = 0;
      };
    std::array<Touch,10> touches;
    bool keys[9] = {};       // W S A D Q E Shift F Space
  };
