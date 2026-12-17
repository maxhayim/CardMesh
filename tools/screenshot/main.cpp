// Renders real screen code (src/ui/DashboardScreen.cpp, src/ui/MapScreen.cpp)
// natively on the host, using a custom in-memory "display driver" instead of
// the Linux framebuffer, and dumps the result as a raw RGB888 file.
//
// This is a real capture of the app's actual UI code -- not a mockup -- but
// it has NOT been confirmed to match rendering on real CardputerZero
// hardware or its emulator (font rasterization, panel gamma, etc. could
// differ). See docs/DEVICE_BUILD.md.
//
// Usage: screenshot <scenario> <out.raw>
//   scenario: "connected", "unreachable", or "map"
//   "map" fetches real OpenStreetMap tiles over the network (into
//   /tmp/cardmesh-screenshot-tiles) to render a real, not mocked, map.
// Output is raw RGB888, 320x170, row-major, no header -- convert with
// tools/screenshot/raw_to_png.py.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include "lvgl.h"

#include "Version.h"
#include "map/TileFetcher.h"
#include "storage/Settings.h"
#include "ui/DashboardModel.h"
#include "ui/DashboardScreen.h"
#include "ui/HomeScreen.h"
#include "ui/LoraMessagesModel.h"
#include "ui/LoraMessagesScreen.h"
#include "ui/MeshCoreMessagesScreen.h"
#include "ui/MeshMonitorMessagesScreen.h"
#include "ui/MapModel.h"
#include "ui/MapScreen.h"
#include "ui/SettingsScreen.h"

namespace {

constexpr int32_t kWidth = 320;
constexpr int32_t kHeight = 170;

uint8_t g_rgb888[kWidth * kHeight * 3];

void flushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
    // LV_COLOR_DEPTH is 16 (RGB565) to match the real device config.
    auto* src = reinterpret_cast<uint16_t*>(px_map);
    for (int32_t y = area->y1; y <= area->y2; y++) {
        for (int32_t x = area->x1; x <= area->x2; x++) {
            const uint16_t pixel = *src++;
            const uint8_t r5 = (pixel >> 11) & 0x1F;
            const uint8_t g6 = (pixel >> 5) & 0x3F;
            const uint8_t b5 = pixel & 0x1F;
            const uint8_t r8 = static_cast<uint8_t>((r5 * 255) / 31);
            const uint8_t g8 = static_cast<uint8_t>((g6 * 255) / 63);
            const uint8_t b8 = static_cast<uint8_t>((b5 * 255) / 31);

            uint8_t* dst = &g_rgb888[(y * kWidth + x) * 3];
            dst[0] = r8;
            dst[1] = g8;
            dst[2] = b8;
        }
    }
    lv_display_flush_ready(disp);
}

void writeRaw(const std::string& outPath) {
    FILE* f = std::fopen(outPath.c_str(), "wb");
    if (f == nullptr) {
        std::fprintf(stderr, "Could not open %s for writing\n", outPath.c_str());
        std::exit(EXIT_FAILURE);
    }
    std::fwrite(g_rgb888, 1, sizeof(g_rgb888), f);
    std::fclose(f);
    std::printf("Wrote %s (%dx%d RGB888)\n", outPath.c_str(), kWidth, kHeight);
}

void renderDashboard(const std::string& scenario, lv_display_t* disp) {
    cardmesh::ui::DashboardModel model;
    {
        std::lock_guard<std::mutex> lock(model.mutex);
        if (scenario == "connected") {
            model.connected = true;
            model.statusMessage = "CONNECTED";
            model.sourceName = "Yeraze StationG2 \xF0\x9F\x9A\x89";
            model.sourceCount = 5;
            model.nodeCount = 127;
            model.activeCount = 83;
            model.channelCount = 8;
            model.unreadCount = 4;
        } else {
            model.connected = false;
            model.statusMessage = "SERVER UNREACHABLE";
        }
    }

    cardmesh::ui::DashboardScreen dashboard(model);
    dashboard.refresh();
    lv_screen_load(dashboard.screenObj());

    lv_timer_handler();
    lv_refr_now(disp);
}

void renderMap(lv_display_t* disp) {
    // Real Twemoji-style pipeline reused here: real HTTP fetch against the
    // real OSM tile server, real disk cache -- not mocked. Mock is only the
    // node position list (this dev machine isn't near real mesh nodes).
    cardmesh::map::TileFetcher tileFetcher(cardmesh::map::TileCache(
        "/tmp/cardmesh-screenshot-tiles", "https://tile.openstreetmap.org/{z}/{x}/{y}.png",
        "CardMesh/0.1.0-screenshot-tool (+https://github.com/maxhayim/cardmeshformeshmonitor)"));
    tileFetcher.start();

    cardmesh::ui::MapModel mapModel;
    {
        std::lock_guard<std::mutex> lock(mapModel.mutex);
        mapModel.connected = true;
        // Miami-Dade area, matching the README's own example node names
        // (Doral, Brickell, Kendall).
        mapModel.nodes = {
            {"!a1", "Doral Base", 25.8195, -80.3553, true},
            {"!a2", "Brickell", 25.7617, -80.1918, false},
            {"!a3", "Kendall Solar", 25.6793, -80.3173, false},
            {"!a4", "MTEDC II", 25.7743, -80.2436, false},
        };
    }

    cardmesh::ui::MapScreen map(mapModel, tileFetcher);
    lv_screen_load(map.screenObj());

    // Tile fetches happen on TileFetcher's background thread; poll refresh()
    // for a few seconds to give them a chance to arrive before rendering.
    for (int i = 0; i < 100; i++) {
        map.refresh();
        lv_timer_handler();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    lv_refr_now(disp);

    tileFetcher.stop();
}

void renderHome(lv_display_t* disp) {
    cardmesh::ui::HomeScreen home;
    home.refresh(/*meshtasticActive=*/true, /*meshCoreActive=*/false, /*meshMonitorActive=*/true);
    lv_screen_load(home.screenObj());
    lv_timer_handler();
    lv_refr_now(disp);
}

void renderHomeMeshCoreDisabled(lv_display_t* disp) {
    cardmesh::ui::HomeScreen home;
    home.refresh(/*meshtasticActive=*/true, /*meshCoreActive=*/false, /*meshMonitorActive=*/true);
    home.setServiceEnabled(cardmesh::ui::HomeTile::MeshCore, false);
    lv_screen_load(home.screenObj());
    lv_timer_handler();
    lv_refr_now(disp);
}

void renderSettings(lv_display_t* disp, int tabIndex, int moveDownSteps = 0) {
    cardmesh::storage::AppSettings settings;
    settings.server = "meshmonitor.local";
    settings.port = 443;
    settings.https = true;
    settings.apiToken = "sample-token";
    settings.tileServerTemplate = "https://tile.openstreetmap.org/{z}/{x}/{y}.png";
    settings.loraNodeNum = 0xA1B2C3D4;
    settings.ownerShortName = "CP0M";
    settings.ownerLongName = "CardputerZero";
    settings.meshCoreDeviceName = "CardputerZero MeshCore";

    cardmesh::ui::SettingsScreen settingsScreen;
    settingsScreen.setVersionText(cardmesh::kVersion);
    settingsScreen.setUpdateStatusText("Up to date");
    settingsScreen.setMeshtasticStatusText("Active");
    settingsScreen.setMeshCoreStatusText("Inactive");
    settingsScreen.renderValues(settings);
    for (int i = 0; i < tabIndex; i++) {
        settingsScreen.nextTab();
    }
    for (int i = 0; i < moveDownSteps; i++) {
        settingsScreen.moveDown();
    }
    if (std::getenv("CARDMESH_SETTINGS_EDITING") != nullptr) {
        settingsScreen.setEditing(true);
        settingsScreen.setEditingText("meshmonitor.local");
    }
    lv_screen_load(settingsScreen.screenObj());
    lv_timer_handler();
    lv_refr_now(disp);
}

void renderMessages(lv_display_t* disp) {
    cardmesh::ui::LoraMessagesModel model;
    {
        std::lock_guard<std::mutex> lock(model.mutex);
        model.radioReady = true;
        model.statusMessage = "LORA: READY";
        model.messages = {
            // toNode is 0xFFFFFFFF (mesh::PacketHeader::kBroadcast, not
            // duplicated here just to avoid a new include) for a normal
            // channel broadcast -- LoraMessagesScreen::formatRow() reads
            // anything else as a direct (1:1) message, so this must not be
            // left at a bare 0 the way earlier test fixtures did.
            {"MediumFast", 0xa1b2c3d4, 0xFFFFFFFFu, "Anyone near Doral?", 0, false, -92.0f, 7.5f},
            {"MediumFast", 0, 0xFFFFFFFFu, "Yeah, just passed Brickell", 0, true, 0, 0},
            // A direct message, both directions -- confirms the "(DM)"/
            // ">> DM !xxxxxxxx:" formatting renders correctly.
            {"MediumFast", 0xa1b2c3d4, 0xdeadbeefu, "Got your message", 0, false, -90.0f, 6.0f},
            {"MediumFast", 0xdeadbeefu, 0xa1b2c3d4, "Meet at the usual spot", 0, true, 0, 0},
        };
    }

    cardmesh::ui::LoraMessagesScreen messages(model);
    messages.setChannelName("MediumFast");
    messages.refresh();
    lv_screen_load(messages.screenObj());
    lv_timer_handler();
    lv_refr_now(disp);
}

void renderMessagesComposing(lv_display_t* disp) {
    cardmesh::ui::LoraMessagesModel model;
    {
        std::lock_guard<std::mutex> lock(model.mutex);
        model.radioReady = true;
        model.statusMessage = "LORA: READY";
        model.messages = {
            {"MediumFast", 0xa1b2c3d4, 0, "Anyone near Doral?", 0, false, -92.0f, 7.5f},
            {"MediumFast", 0, 0, "Yeah, just passed Brickell", 0, true, 0, 0},
        };
    }

    cardmesh::ui::LoraMessagesScreen messages(model);
    messages.setChannelName("MediumFast");
    messages.refresh();
    messages.setComposing(true);
    messages.setComposeText("On my way, 10 min out");
    lv_screen_load(messages.screenObj());
    lv_timer_handler();
    lv_refr_now(disp);
}

void renderMessagesChannels(lv_display_t* disp) {
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    cardmesh::ui::LoraMessagesModel model;
    {
        std::lock_guard<std::mutex> lock(model.mutex);
        model.radioReady = true;
        model.statusMessage = "LORA: READY";
        model.messages = {
            {"MediumFast", 0xa1b2c3d4, 0, "Anyone near Doral?", now - 600, false, -92.0f, 7.5f},
            {"MediumFast", 0, 0, "Yeah, just passed Brickell", now - 120, true, 0, 0},
            {"Kendall", 0x15dad68, 0, "Hello Cardputer", now - 9000, false, -80.0f, 5.0f},
        };
    }

    cardmesh::ui::LoraMessagesScreen messages(model);
    messages.setChannelName("MediumFast");
    messages.setKnownChannelNames({"MediumFast", "Kendall", "Ops"});
    messages.refresh();
    messages.setViewMode(cardmesh::ui::LoraViewMode::Channels);
    messages.refresh();
    lv_screen_load(messages.screenObj());
    lv_timer_handler();
    lv_refr_now(disp);
}

void renderMessagesChannelsCursor(lv_display_t* disp) {
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    cardmesh::ui::LoraMessagesModel model;
    {
        std::lock_guard<std::mutex> lock(model.mutex);
        model.radioReady = true;
        model.statusMessage = "LORA: READY";
        model.messages = {
            {"MediumFast", 0xa1b2c3d4, 0, "Anyone near Doral?", now - 600, false, -92.0f, 7.5f},
            {"MediumFast", 0, 0, "Yeah, just passed Brickell", now - 120, true, 0, 0},
            {"Kendall", 0x15dad68, 0, "Hello Cardputer", now - 9000, false, -80.0f, 5.0f},
        };
    }

    cardmesh::ui::LoraMessagesScreen messages(model);
    messages.setChannelName("MediumFast");
    messages.setKnownChannelNames({"MediumFast", "Kendall", "Ops"});
    messages.refresh();
    messages.setViewMode(cardmesh::ui::LoraViewMode::Channels);
    messages.refresh();
    messages.moveChannelsCursor(1);
    lv_screen_load(messages.screenObj());
    lv_timer_handler();
    lv_refr_now(disp);
}

void renderMessagesNodes(lv_display_t* disp) {
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    cardmesh::ui::LoraMessagesModel model;
    {
        std::lock_guard<std::mutex> lock(model.mutex);
        model.radioReady = true;
        model.statusMessage = "LORA: READY";
        model.nodes = {
            {0xa1b2c3d4, now - 30, -92.0f, 7.5f, true, 81, 3600},
            {0x15dad68, now - 420, -80.0f, 5.0f, false, -1, 0},
            {0x64ecf571, now - 5400, -104.0f, 2.0f, false, -1, 0},
        };
    }

    cardmesh::ui::LoraMessagesScreen messages(model);
    messages.setChannelName("MediumFast");
    messages.setViewMode(cardmesh::ui::LoraViewMode::Nodes);
    messages.refresh();
    lv_screen_load(messages.screenObj());
    lv_timer_handler();
    lv_refr_now(disp);
}

void renderMeshCoreMessages(lv_display_t* disp) {
    cardmesh::ui::MeshCoreMessagesModel model;
    {
        std::lock_guard<std::mutex> lock(model.mutex);
        model.radioReady = true;
        model.statusMessage = "MESHCORE: READY";
        model.messages = {
            {"Repeater1", "Anyone near Doral?", 0, false, -92.0f, 7.5f},
            {"", "Yeah, just passed Brickell", 0, true, 0, 0},
        };
    }

    cardmesh::ui::MeshCoreMessagesScreen messages(model);
    messages.setChannelName("Public");
    messages.refresh();
    lv_screen_load(messages.screenObj());
    lv_timer_handler();
    lv_refr_now(disp);
}

void renderMeshCoreMessagesNodes(lv_display_t* disp) {
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    cardmesh::ui::MeshCoreMessagesModel model;
    {
        std::lock_guard<std::mutex> lock(model.mutex);
        model.radioReady = true;
        model.statusMessage = "MESHCORE: READY";
        model.nodes = {
            {"Repeater1", now - 30, -92.0f, 7.5f, true, 25.7617, -80.1918},
            {"Repeater2", now - 5400, -104.0f, 2.0f, false, 0.0, 0.0},
        };
    }

    cardmesh::ui::MeshCoreMessagesScreen messages(model);
    messages.setChannelName("Public");
    messages.setViewMode(cardmesh::ui::MeshCoreViewMode::Nodes);
    messages.refresh();
    lv_screen_load(messages.screenObj());
    lv_timer_handler();
    lv_refr_now(disp);
}

void renderMeshMonitorMessages(lv_display_t* disp) {
    cardmesh::ui::MeshMonitorMessagesModel model;
    {
        std::lock_guard<std::mutex> lock(model.mutex);
        cardmesh::models::Message incoming;
        incoming.senderName = "!8469da0a";
        incoming.text = "Anyone near Doral?";
        cardmesh::models::Message outgoing;
        outgoing.senderName = "me";
        outgoing.text = "Yeah, just passed Brickell";
        model.messages = {incoming, outgoing};
    }

    cardmesh::ui::MeshMonitorMessagesScreen messages(model);
    messages.refresh();
    lv_screen_load(messages.screenObj());
    lv_timer_handler();
    lv_refr_now(disp);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr,
                      "Usage: %s "
                      "<connected|unreachable|map|home|settings|settings-meshtastic|settings-meshcore|"
                      "settings-meshmonitor|messages|messages-composing> <out.raw>\n",
                      argv[0]);
        return EXIT_FAILURE;
    }
    const std::string scenario = argv[1];
    const std::string outPath = argv[2];

#ifdef CARDMESH_LOGO_DIR_DEFAULT
    // HomeScreen.cpp's logoDir() defaults to the on-device install path,
    // which doesn't exist on the host -- point it at this repo's real logo
    // assets instead, unless the caller already set an override.
    setenv("CARDMESH_LOGO_DIR", CARDMESH_LOGO_DIR_DEFAULT, 0);
#endif

    lv_init();
    lv_lodepng_init();  // needed by DashboardScreen's imgfont and MapScreen's tiles

    lv_display_t* disp = lv_display_create(kWidth, kHeight);
    static uint16_t buf[kWidth * kHeight];
    lv_display_set_buffers(disp, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(disp, flushCb);

    if (scenario == "map") {
        renderMap(disp);
    } else if (scenario == "home-meshcore-disabled") {
        renderHomeMeshCoreDisabled(disp);
    } else if (scenario == "home") {
        renderHome(disp);
    } else if (scenario == "settings") {
        renderSettings(disp, 0);
    } else if (scenario == "settings-meshtastic") {
        renderSettings(disp, 1);
    } else if (scenario == "settings-meshcore") {
        renderSettings(disp, 2);
    } else if (scenario == "settings-meshmonitor") {
        renderSettings(disp, 3);
    } else if (scenario == "settings-meshtastic-scrolled") {
        renderSettings(disp, 1, 5);
    } else if (scenario == "settings-meshtastic-scrolled-more") {
        renderSettings(disp, 1, 8);
    } else if (scenario == "messages") {
        renderMessages(disp);
    } else if (scenario == "messages-composing") {
        renderMessagesComposing(disp);
    } else if (scenario == "messages-channels") {
        renderMessagesChannels(disp);
    } else if (scenario == "messages-channels-cursor") {
        renderMessagesChannelsCursor(disp);
    } else if (scenario == "messages-nodes") {
        renderMessagesNodes(disp);
    } else if (scenario == "meshcore-messages") {
        renderMeshCoreMessages(disp);
    } else if (scenario == "meshcore-messages-nodes") {
        renderMeshCoreMessagesNodes(disp);
    } else if (scenario == "meshmonitor-messages") {
        renderMeshMonitorMessages(disp);
    } else {
        renderDashboard(scenario, disp);
    }

    writeRaw(outPath);
    return EXIT_SUCCESS;
}
