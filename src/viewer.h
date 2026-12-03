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
    Viewer(Tempest::Device& device, World* world, const Float3& start);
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
    Float3 forward() const;

    static constexpr int MaxFramesInFlight = 2;

    Tempest::Device&         device;
    World*                   world;
    Tempest::Swapchain       swapchain;
    Tempest::ZBuffer         zbuffer;
    Tempest::RenderPipeline  pso;
    Tempest::RenderPipeline  psoWater;
    Tempest::RenderPipeline  psoSky;

    void drawSky(Tempest::Encoder<Tempest::CommandBuffer>& enc, float aspect);
    std::array<Tempest::CommandBuffer,MaxFramesInFlight> commands;
    std::array<Tempest::Fence,MaxFramesInFlight>         fences;
    uint8_t                  frame = 0;

    Float3     camPos;
    float    yaw = 0, pitch = -0.15f;
    uint64_t lastTick = 0;

    struct Touch {
      bool  active = false;
      bool  move   = false;  // left half: movement stick, right half: look
      int   x0 = 0, y0 = 0, x = 0, y = 0;
      };
    std::array<Touch,10> touches;
    bool keys[8] = {};       // W S A D Q E Shift
  };
