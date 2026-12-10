#include "TestClient.hpp"

#include "compositor/server/LayerSurfaces.hpp"

using namespace LunaDash;

namespace {

struct PopupEvents {
  int x = 0, y = 0, width = 0, height = 0;
  std::uint32_t serial = 0;
};

} // namespace

int main() {
  test::startClean();
  DisplayServer::Options options;
  options.platform = "headless";
  options.outputSize = {640, 360};
  std::string error;
  auto loop = MainLoop::create();
  auto server = DisplayServer::create(*loop, options, &error);
  CHECK(server);
  auto layers = LayerSurfaces::create(*server);
  CHECK(layers);
  int usableChanges = 0;
  auto onUsable = layers->usableAreaChanged.connect([&] { ++usableChanges; });
  CHECK(server->start("ludash-test-layers", &error));
  const DisplayServer::Output &output = *server->primaryOutput();
  CHECK(layers->usableArea(output) == Rect(0, 0, 640, 360));

  test::Steps steps;
  std::thread clientThread([&] {
    test::Client client("ludash-test-layers");
    CHECK(client.layerShell && client.wmBase);
    // A panel along the top reserves its height.
    test::LayerClient panel(client, ZWLR_LAYER_SHELL_V1_LAYER_TOP,
                            [](zwlr_layer_surface_v1 *l) {
                              zwlr_layer_surface_v1_set_anchor(
                                  l, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
                                         ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
                                         ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
                              zwlr_layer_surface_v1_set_size(l, 0, 30);
                              zwlr_layer_surface_v1_set_exclusive_zone(l, 30);
                            });
    CHECK(panel.width == 640 && panel.height == 30);
    panel.map(client, 0xff202020);
    // Then something filling what is left.
    test::LayerClient fill(client, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM,
                           [](zwlr_layer_surface_v1 *l) {
                             zwlr_layer_surface_v1_set_anchor(
                                 l, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
                                        ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                        ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
                                        ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
                           });
    CHECK(fill.width == 640 && fill.height == 330);
    fill.map(client, 0xff404040);
    steps.reached(1);

    // A menu from the panel's right end slides back onto the output.
    xdg_positioner *rules =
        client.keep(xdg_wm_base_create_positioner(client.wmBase));
    xdg_positioner_set_size(rules, 100, 50);
    xdg_positioner_set_anchor_rect(rules, 600, 0, 40, 30);
    xdg_positioner_set_anchor(rules, XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT);
    xdg_positioner_set_gravity(rules, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
    xdg_positioner_set_constraint_adjustment(
        rules, XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X);
    wl_surface *menuSurface =
        client.keep(wl_compositor_create_surface(client.compositor));
    xdg_surface *menuXdg =
        client.keep(xdg_wm_base_get_xdg_surface(client.wmBase, menuSurface));
    xdg_popup *menu =
        client.keep(xdg_surface_get_popup(menuXdg, nullptr, rules));
    PopupEvents events;
    static const xdg_popup_listener kPopup = {
        .configure =
            [](void *data, xdg_popup *, std::int32_t x, std::int32_t y,
               std::int32_t width, std::int32_t height) {
              auto *e = static_cast<PopupEvents *>(data);
              e->x = x;
              e->y = y;
              e->width = width;
              e->height = height;
            },
        .popup_done = [](void *, xdg_popup *) {},
        .repositioned = [](void *, xdg_popup *, std::uint32_t) {},
    };
    xdg_popup_add_listener(menu, &kPopup, &events);
    zwlr_layer_surface_v1_get_popup(panel.layer, menu);
    wl_surface_commit(menuSurface);
    CHECK(client.roundtrip());
    CHECK(events.x == 540 && events.y == 30 && events.width == 100 &&
          events.height == 50);

    // Without the panel, the rest takes the whole output.
    client.drop(menu);
    xdg_popup_destroy(menu);
    client.drop(panel.layer);
    zwlr_layer_surface_v1_destroy(panel.layer);
    CHECK(client.roundtrip());
    steps.reached(2);
    client.disconnect();
    steps.finished = true;
  });

  steps.serve(*server, [&](int step) {
    switch (step) {
    case 1: {
      CHECK(layers->usableArea(output) == Rect(0, 30, 640, 330));
      CHECK(usableChanges == 1);
      // The panel on top, the rest below it.
      const auto top = server->scene().nodeAt(10, 10);
      CHECK(top && top->node->data && top->y == 10);
      const auto below = server->scene().nodeAt(10, 100);
      CHECK(below && below->node->data && below->y == 70);
      CHECK(top->node->data != below->node->data);
      break;
    }
    case 2:
      CHECK(layers->usableArea(output) == Rect(0, 0, 640, 360));
      CHECK(usableChanges == 2);
      break;
    }
  });
  clientThread.join();
  return 0;
}
