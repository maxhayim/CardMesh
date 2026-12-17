// CardputerZero device entry point (LVGL + Linux framebuffer/evdev).
//
// This is the executable packaged as `cardmesh` in the arm64 .deb. It has
// NOT been run against real CardputerZero hardware or the online emulator —
// see docs/DEVICE_BUILD.md for exactly what is and isn't verified.

#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <thread>
#include <vector>

#include "lvgl.h"

#include "Version.h"
#include "map/TileFetcher.h"
#include "storage/Settings.h"
#include "storage/SettingsCli.h"
#include "ui/BootScreen.h"
#include "ui/DashboardModel.h"
#include "ui/DashboardScreen.h"
#include "ui/EvdevKeyboard.h"
#include "ui/HomeScreen.h"
#include "ui/LoraMessagesModel.h"
#include "ui/LoraMessagesScreen.h"
#include "ui/MapModel.h"
#include "ui/MapScreen.h"
#include "ui/MeshCoreMessagesModel.h"
#include "ui/MeshCoreMessagesScreen.h"
#include "ui/MeshCoreWorker.h"
#include "ui/MeshMonitorMessagesModel.h"
#include "ui/MeshMonitorMessagesScreen.h"
#include "ui/MeshtasticWorker.h"
#include "ui/NetworkWorker.h"
#include "ui/SettingsScreen.h"
#include "update/UpdateWorker.h"
#include "mesh/ChannelKey.h"
#include "mesh/DeviceRole.h"
#include "mesh/LoraRegions.h"
#include "mesh/MeshPacketCodec.h"
#include "mesh/ModemPresets.h"

namespace {

std::string envOr(const char* name, const std::string& fallback) {
    const char* value = std::getenv(name);
    return (value != nullptr && value[0] != '\0') ? std::string(value) : fallback;
}

// Milliseconds since process start, for diagnostic logs -- lets a reader
// tell "the UI thread is still ticking, just nothing changed" apart from
// "the UI thread stopped advancing entirely" by comparing gaps between
// consecutive log lines, including the main-loop heartbeat below.
long long logMs() {
    // A raw steady_clock reading (no per-TU "start" epoch subtracted) is a
    // single, process-wide monotonic timeline shared by ui_main.cpp,
    // MeshtasticWorker.cpp, and MeshCoreWorker.cpp -- subtracting an
    // independent "first call in this translation unit" epoch per file (the
    // earlier version of this helper) silently produced three unrelated
    // clocks, which made cross-file [nav]/[worker] gaps meaningless.
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// See MeshtasticWorker.cpp's identical helper -- lets a reader confirm every
// [nav]/heartbeat line below shares the same tag (the main thread), so a
// stall showing up here, rather than only in [worker] lines, means the main
// loop itself is blocked, not just a worker's background thread.
std::string threadTag() {
    std::ostringstream oss;
    oss << std::this_thread::get_id();
    return oss.str();
}

enum class ActiveScreen { Home, Dashboard, Map, Messages, RelayMessages, MeshCore, Settings };

const char* activeScreenName(ActiveScreen screen) {
    switch (screen) {
        case ActiveScreen::Home: return "Home";
        case ActiveScreen::Dashboard: return "Dashboard";
        case ActiveScreen::Map: return "Map";
        case ActiveScreen::Messages: return "Messages";
        case ActiveScreen::RelayMessages: return "RelayMessages";
        case ActiveScreen::MeshCore: return "MeshCore";
        case ActiveScreen::Settings: return "Settings";
    }
    return "?";
}

// Handles `cardmesh --set/--get/--list` (see SettingsCli.h) as a terminal/
// SSH alternative to the on-device Settings screen -- requested after a
// user asked whether settings could be changed remotely instead of walking
// the physical keyboard through the Settings UI. Returns the process exit
// code if `argv` named one of these flags, or std::nullopt for anything
// else (including no args at all), so main() knows to fall through to the
// normal LVGL launch unchanged. Runs before lv_init()/the framebuffer and
// input device are opened, so it works over a plain SSH session with no
// display attached.
std::optional<int> runSettingsCli(int argc, char** argv, cardmesh::storage::AppSettings& settings) {
    if (argc < 2) {
        return std::nullopt;
    }
    const std::string arg1 = argv[1];

    if (arg1 == "--list") {
        for (const auto& key : cardmesh::storage::settingsCliKeys()) {
            std::cout << key << "=" << *cardmesh::storage::settingsCliGet(settings, key) << "\n";
        }
        return EXIT_SUCCESS;
    }

    if (arg1 == "--get") {
        if (argc < 3) {
            std::cerr << "Usage: cardmesh --get <key>\n";
            return EXIT_FAILURE;
        }
        const auto value = cardmesh::storage::settingsCliGet(settings, argv[2]);
        if (!value.has_value()) {
            std::cerr << "Unknown setting \"" << argv[2] << "\"\n";
            return EXIT_FAILURE;
        }
        std::cout << *value << "\n";
        return EXIT_SUCCESS;
    }

    if (arg1 == "--set") {
        if (argc < 3) {
            std::cerr << "Usage: cardmesh --set <key>=<value>\n";
            return EXIT_FAILURE;
        }
        const std::string arg = argv[2];
        const auto eq = arg.find('=');
        if (eq == std::string::npos) {
            std::cerr << "Usage: cardmesh --set <key>=<value>\n";
            return EXIT_FAILURE;
        }
        const std::string key = arg.substr(0, eq);
        const std::string value = arg.substr(eq + 1);
        std::string error;
        if (!cardmesh::storage::settingsCliSet(settings, key, value, error)) {
            std::cerr << error << "\n";
            return EXIT_FAILURE;
        }
        if (!cardmesh::storage::Settings::save(settings)) {
            std::cerr << "Failed to save " << cardmesh::storage::Settings::defaultConfigPath() << "\n";
            return EXIT_FAILURE;
        }
        std::cout << key << "=" << value << "\n";
        return EXIT_SUCCESS;
    }

    return std::nullopt;  // unrecognized arg(s): fall through to the normal UI launch
}

// Handles `cardmesh --contact <add|remove|list> ...` -- manages
// storage::AppSettings::meshCoreContacts (see Settings.h), the local
// "address book" of MeshCore direct-message contacts. There's no live
// advert-driven auto-add in this codebase yet (see MeshCoreWorker::
// pollIncoming's ADVERT handling, which there isn't any of), so a contact
// is added explicitly from a public key read off the other device (e.g.
// via its own "add as contact" prompt, which is what this is for).
std::optional<int> runContactCli(int argc, char** argv, cardmesh::storage::AppSettings& settings) {
    if (argc < 2 || std::string(argv[1]) != "--contact") {
        return std::nullopt;
    }
    if (argc < 3) {
        std::cerr << "Usage: cardmesh --contact <add|remove|list> ...\n";
        return EXIT_FAILURE;
    }
    const std::string action = argv[2];

    if (action == "list") {
        for (const auto& contact : settings.meshCoreContacts) {
            std::cout << contact.name << "=" << contact.publicKeyHex << "\n";
        }
        return EXIT_SUCCESS;
    }

    if (action == "add") {
        if (argc < 5) {
            std::cerr << "Usage: cardmesh --contact add <name> <publicKeyHex>\n";
            return EXIT_FAILURE;
        }
        const std::string name = argv[3];
        const std::string publicKeyHex = argv[4];
        if (publicKeyHex.size() != 64 ||
            !std::all_of(publicKeyHex.begin(), publicKeyHex.end(), [](unsigned char c) { return std::isxdigit(c); })) {
            std::cerr << "publicKeyHex must be exactly 64 hex characters (a 32-byte Ed25519 public key)\n";
            return EXIT_FAILURE;
        }
        for (auto& contact : settings.meshCoreContacts) {
            if (contact.name == name) {
                contact.publicKeyHex = publicKeyHex;  // update existing
                cardmesh::storage::Settings::save(settings);
                std::cout << "updated " << name << "\n";
                return EXIT_SUCCESS;
            }
        }
        settings.meshCoreContacts.push_back({name, publicKeyHex});
        cardmesh::storage::Settings::save(settings);
        std::cout << "added " << name << "\n";
        return EXIT_SUCCESS;
    }

    if (action == "remove") {
        if (argc < 4) {
            std::cerr << "Usage: cardmesh --contact remove <name>\n";
            return EXIT_FAILURE;
        }
        const std::string name = argv[3];
        auto& contacts = settings.meshCoreContacts;
        const auto before = contacts.size();
        contacts.erase(std::remove_if(contacts.begin(), contacts.end(),
                                       [&](const cardmesh::storage::MeshCoreContact& c) { return c.name == name; }),
                        contacts.end());
        if (contacts.size() == before) {
            std::cerr << "No contact named \"" << name << "\"\n";
            return EXIT_FAILURE;
        }
        cardmesh::storage::Settings::save(settings);
        std::cout << "removed " << name << "\n";
        return EXIT_SUCCESS;
    }

    std::cerr << "Unknown contact action \"" << action << "\" (expected add, remove, or list)\n";
    return EXIT_FAILURE;
}

// Handles `cardmesh --meshcore-channel <add|remove|list> ...` -- manages
// storage::AppSettings::meshCoreChannels (see Settings.h), MeshCore group
// channels beyond the always-known "Public" one. There's no MeshMonitor-
// equivalent server to pull these from (unlike Meshtastic's channels), so
// this is the only way to add one: enter the same 16-byte secret (hex-
// encoded) another real MeshCore device on that channel already has.
std::optional<int> runMeshCoreChannelCli(int argc, char** argv, cardmesh::storage::AppSettings& settings) {
    if (argc < 2 || std::string(argv[1]) != "--meshcore-channel") {
        return std::nullopt;
    }
    if (argc < 3) {
        std::cerr << "Usage: cardmesh --meshcore-channel <add|remove|list> ...\n";
        return EXIT_FAILURE;
    }
    const std::string action = argv[2];

    if (action == "list") {
        for (const auto& channel : settings.meshCoreChannels) {
            std::cout << channel.name << "=" << channel.secretHex << "\n";
        }
        return EXIT_SUCCESS;
    }

    if (action == "add") {
        if (argc < 5) {
            std::cerr << "Usage: cardmesh --meshcore-channel add <name> <secretHex>\n";
            return EXIT_FAILURE;
        }
        const std::string name = argv[3];
        const std::string secretHex = argv[4];
        if (secretHex.size() != 32 ||
            !std::all_of(secretHex.begin(), secretHex.end(), [](unsigned char c) { return std::isxdigit(c); })) {
            std::cerr << "secretHex must be exactly 32 hex characters (a 16-byte MeshCore channel secret)\n";
            return EXIT_FAILURE;
        }
        for (auto& channel : settings.meshCoreChannels) {
            if (channel.name == name) {
                channel.secretHex = secretHex;  // update existing
                cardmesh::storage::Settings::save(settings);
                std::cout << "updated " << name << "\n";
                return EXIT_SUCCESS;
            }
        }
        settings.meshCoreChannels.push_back({name, secretHex});
        cardmesh::storage::Settings::save(settings);
        std::cout << "added " << name << "\n";
        return EXIT_SUCCESS;
    }

    if (action == "remove") {
        if (argc < 4) {
            std::cerr << "Usage: cardmesh --meshcore-channel remove <name>\n";
            return EXIT_FAILURE;
        }
        const std::string name = argv[3];
        auto& channels = settings.meshCoreChannels;
        const auto before = channels.size();
        channels.erase(std::remove_if(channels.begin(), channels.end(),
                                       [&](const cardmesh::storage::MeshCoreChannelConfig& c) { return c.name == name; }),
                        channels.end());
        if (channels.size() == before) {
            std::cerr << "No channel named \"" << name << "\"\n";
            return EXIT_FAILURE;
        }
        cardmesh::storage::Settings::save(settings);
        std::cout << "removed " << name << "\n";
        return EXIT_SUCCESS;
    }

    std::cerr << "Unknown meshcore-channel action \"" << action << "\" (expected add, remove, or list)\n";
    return EXIT_FAILURE;
}

constexpr auto kSendRadioReadyTimeout = std::chrono::seconds(5);
constexpr auto kSendConfirmTimeout = std::chrono::seconds(5);

// Brings up the radio, queues one text message, waits for it to actually
// go out (confirmed by polling for a matching `outgoing` entry -- the
// workers only record one once radio_.send() itself reports success, same
// signal the interactive UI relies on), then shuts the radio back down.
// Used by runSendCli below for a one-shot headless send instead of the
// interactive app's continuously-running worker.
bool sendOverMeshtastic(cardmesh::storage::AppSettings& settings, const std::string& text) {
    using namespace std::chrono_literals;
    cardmesh::ui::LoraMessagesModel messages;
    cardmesh::ui::MapModel mapModel;
    cardmesh::ui::MeshtasticWorker worker(settings, messages, mapModel);
    worker.start();

    bool ready = false;
    const auto readyDeadline = std::chrono::steady_clock::now() + kSendRadioReadyTimeout;
    while (std::chrono::steady_clock::now() < readyDeadline) {
        {
            std::lock_guard<std::mutex> lock(messages.mutex);
            if (messages.radioReady) {
                ready = true;
                break;
            }
        }
        if (!worker.isRunning()) break;  // run() already exited: radio_.begin() failed
        std::this_thread::sleep_for(50ms);
    }
    if (!ready) {
        std::string status;
        {
            std::lock_guard<std::mutex> lock(messages.mutex);
            status = messages.statusMessage;
        }
        std::cerr << "meshtastic: radio not ready (" << status << ")\n";
        worker.stop();
        return false;
    }

    // channelNames() always has at least the Primary channel (see
    // MeshtasticWorker's constructor), named after the configured modem
    // preset (e.g. "LongFast") rather than a fixed string.
    const std::string channel = worker.channelNames().front();
    if (!worker.sendText(channel, text)) {
        std::cerr << "meshtastic: failed to queue message\n";
        worker.stop();
        return false;
    }

    bool confirmed = false;
    const auto confirmDeadline = std::chrono::steady_clock::now() + kSendConfirmTimeout;
    while (std::chrono::steady_clock::now() < confirmDeadline && !confirmed) {
        {
            std::lock_guard<std::mutex> lock(messages.mutex);
            for (const auto& entry : messages.messages) {
                if (entry.outgoing && entry.text == text) {
                    confirmed = true;
                    break;
                }
            }
        }
        if (!confirmed) std::this_thread::sleep_for(50ms);
    }
    worker.stop();

    if (confirmed) {
        std::cout << "meshtastic: sent on \"" << channel << "\"\n";
    } else {
        std::cerr << "meshtastic: no send confirmation within timeout (may not have transmitted)\n";
    }
    return confirmed;
}

bool sendOverMeshCore(cardmesh::storage::AppSettings& settings, const std::string& text) {
    using namespace std::chrono_literals;
    cardmesh::ui::MeshCoreMessagesModel messages;
    cardmesh::ui::MapModel mapModel;
    cardmesh::ui::MeshCoreWorker worker(settings, messages, mapModel);
    worker.setSuppressAdvert(true);
    worker.start();

    bool ready = false;
    const auto readyDeadline = std::chrono::steady_clock::now() + kSendRadioReadyTimeout;
    while (std::chrono::steady_clock::now() < readyDeadline) {
        {
            std::lock_guard<std::mutex> lock(messages.mutex);
            if (messages.radioReady) {
                ready = true;
                break;
            }
        }
        if (!worker.isRunning()) break;
        std::this_thread::sleep_for(50ms);
    }
    if (!ready) {
        std::string status;
        {
            std::lock_guard<std::mutex> lock(messages.mutex);
            status = messages.statusMessage;
        }
        std::cerr << "meshcore: radio not ready (" << status << ")\n";
        worker.stop();
        return false;
    }

    constexpr const char* kPublicChannel = "Public";  // see MeshCoreWorker's makePublicChannel()
    if (!worker.sendText(kPublicChannel, text)) {
        std::cerr << "meshcore: failed to queue message\n";
        worker.stop();
        return false;
    }

    bool confirmed = false;
    const auto confirmDeadline = std::chrono::steady_clock::now() + kSendConfirmTimeout;
    while (std::chrono::steady_clock::now() < confirmDeadline && !confirmed) {
        {
            std::lock_guard<std::mutex> lock(messages.mutex);
            for (const auto& entry : messages.messages) {
                if (entry.outgoing && entry.text == text) {
                    confirmed = true;
                    break;
                }
            }
        }
        if (!confirmed) std::this_thread::sleep_for(50ms);
    }
    worker.stop();

    if (confirmed) {
        std::cout << "meshcore: sent on \"" << kPublicChannel << "\"\n";
    } else {
        std::cerr << "meshcore: no send confirmation within timeout (may not have transmitted)\n";
    }
    return confirmed;
}

// Fires this node's MeshCore identity advert (PAYLOAD_TYPE_ADVERT) once,
// standalone -- for `cardmesh --send meshcore-advert`, when the goal is
// just to (re-)announce this device's public key to the mesh, not to send
// a text message. Unlike sendOverMeshCore, does NOT call
// setSuppressAdvert(true): MeshCoreWorker::run() always fires its advert
// on the very first loop iteration when unsuppressed (see run()'s
// lastAdvert initialization), so simply starting the worker and giving it
// a moment to reach that first iteration is enough. There's no
// over-the-air confirmation for an advert the way there is for a text
// send (no matching "outgoing" message-log entry), so this can only
// confirm the local radio was ready to transmit, not that the advert
// itself completed -- same caveat as every other --send confirmation in
// this file.
bool sendMeshCoreAdvert(cardmesh::storage::AppSettings& settings) {
    using namespace std::chrono_literals;
    cardmesh::ui::MeshCoreMessagesModel messages;
    cardmesh::ui::MapModel mapModel;
    cardmesh::ui::MeshCoreWorker worker(settings, messages, mapModel);
    worker.start();

    bool ready = false;
    const auto readyDeadline = std::chrono::steady_clock::now() + kSendRadioReadyTimeout;
    while (std::chrono::steady_clock::now() < readyDeadline) {
        {
            std::lock_guard<std::mutex> lock(messages.mutex);
            if (messages.radioReady) {
                ready = true;
                break;
            }
        }
        if (!worker.isRunning()) break;
        std::this_thread::sleep_for(50ms);
    }
    if (!ready) {
        std::string status;
        {
            std::lock_guard<std::mutex> lock(messages.mutex);
            status = messages.statusMessage;
        }
        std::cerr << "meshcore: radio not ready (" << status << ")\n";
        worker.stop();
        return false;
    }

    // Give run()'s loop a moment to reach its first iteration (where the
    // unsuppressed advert fires) before tearing the worker back down.
    std::this_thread::sleep_for(300ms);
    worker.stop();

    std::cout << "meshcore: identity advert sent -- no over-the-air confirmation available, check a receiving node\n";
    return true;
}

// Sends a direct (1:1, non-group) MeshCore text message to a known contact
// -- for `cardmesh --send meshcore-direct <contactName> <message>`. The
// contact must already exist (storage::AppSettings::meshCoreContacts, see
// runContactCli's `--contact add`) -- this is the CLI path for actually
// using a contact once a real device has prompted the user to add one
// (see MeshCoreWorker::sendDirectText/decodeMeshCoreDirectText).
bool sendMeshCoreDirect(cardmesh::storage::AppSettings& settings, const std::string& contactName, const std::string& text) {
    using namespace std::chrono_literals;
    cardmesh::ui::MeshCoreMessagesModel messages;
    cardmesh::ui::MapModel mapModel;
    cardmesh::ui::MeshCoreWorker worker(settings, messages, mapModel);
    worker.setSuppressAdvert(true);
    worker.start();

    bool ready = false;
    const auto readyDeadline = std::chrono::steady_clock::now() + kSendRadioReadyTimeout;
    while (std::chrono::steady_clock::now() < readyDeadline) {
        {
            std::lock_guard<std::mutex> lock(messages.mutex);
            if (messages.radioReady) {
                ready = true;
                break;
            }
        }
        if (!worker.isRunning()) break;
        std::this_thread::sleep_for(50ms);
    }
    if (!ready) {
        std::string status;
        {
            std::lock_guard<std::mutex> lock(messages.mutex);
            status = messages.statusMessage;
        }
        std::cerr << "meshcore: radio not ready (" << status << ")\n";
        worker.stop();
        return false;
    }

    if (!worker.sendDirectText(contactName, text)) {
        std::cerr << "meshcore: no contact named \"" << contactName << "\" (see cardmesh --contact add)\n";
        worker.stop();
        return false;
    }

    bool confirmed = false;
    const auto confirmDeadline = std::chrono::steady_clock::now() + kSendConfirmTimeout;
    while (std::chrono::steady_clock::now() < confirmDeadline && !confirmed) {
        {
            std::lock_guard<std::mutex> lock(messages.mutex);
            for (const auto& entry : messages.messages) {
                if (entry.outgoing && entry.text == text) {
                    confirmed = true;
                    break;
                }
            }
        }
        if (!confirmed) std::this_thread::sleep_for(50ms);
    }
    worker.stop();

    if (confirmed) {
        std::cout << "meshcore: direct message sent to \"" << contactName << "\"\n";
    } else {
        std::cerr << "meshcore: no send confirmation within timeout (may not have transmitted)\n";
    }
    return confirmed;
}

// Handles `cardmesh --send <meshtastic|meshcore|both> <message>` -- a
// headless alternative to composing from the on-device chat screens,
// broadcasting on the direct-LoRa public channel(s) over a plain SSH
// session with no physical keyboard/screen interaction at all. Mirrors
// runSettingsCli's contract (exit code if argv named this flag,
// std::nullopt otherwise) and likewise runs before lv_init(). Meshtastic
// and MeshCore share one physical radio and can't run at once (see
// MeshCoreWorker.h) -- "both" sends them one after the other, same as the
// interactive app's manual toggle.
std::optional<int> runSendCli(int argc, char** argv, cardmesh::storage::AppSettings& settings) {
    if (argc < 2 || std::string(argv[1]) != "--send") {
        return std::nullopt;
    }
    if (argc < 3) {
        std::cerr << "Usage: cardmesh --send <meshtastic|meshcore|both> <message>\n"
                      "       cardmesh --send meshcore-advert\n"
                      "       cardmesh --send meshcore-direct <contactName> <message>\n";
        return EXIT_FAILURE;
    }
    const std::string target = argv[2];
    if (target == "meshcore-advert") {
        return sendMeshCoreAdvert(settings) ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (target == "meshcore-direct") {
        if (argc < 5) {
            std::cerr << "Usage: cardmesh --send meshcore-direct <contactName> <message>\n";
            return EXIT_FAILURE;
        }
        return sendMeshCoreDirect(settings, argv[3], argv[4]) ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc < 4) {
        std::cerr << "Usage: cardmesh --send <meshtastic|meshcore|both> <message>\n";
        return EXIT_FAILURE;
    }
    const std::string text = argv[3];
    if (target != "meshtastic" && target != "meshcore" && target != "both") {
        std::cerr << "Unknown send target \"" << target
                   << "\" (expected meshtastic, meshcore, both, meshcore-advert, or meshcore-direct)\n";
        return EXIT_FAILURE;
    }

    bool ok = true;
    if (target == "meshtastic" || target == "both") {
        ok = sendOverMeshtastic(settings, text) && ok;
    }
    if (target == "meshcore" || target == "both") {
        ok = sendOverMeshCore(settings, text) && ok;
    }
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}

}  // namespace

int main(int argc, char** argv) {
    auto settings = cardmesh::storage::Settings::load();
    if (!settings.has_value()) {
        // First run: no config file yet. Exiting here (the previous
        // behavior) is a launch-blocking bug confirmed on real hardware
        // (GitHub issue #5) -- the launcher shows its own "loading" dialog
        // while this process starts, the process prints to stderr (which
        // the launcher never surfaces to the user) and exits in well under
        // a second, so it looks exactly like "the app doesn't launch" with
        // no visible error. There is no first-run setup screen, so fall
        // back to defaults and let the user configure the MeshMonitor
        // server afterward from the in-app Settings screen -- direct
        // Meshtastic/MeshCore over the onboard LoRa hat doesn't need a
        // MeshMonitor server at all, so the app is fully usable without one
        // configured yet. Best-effort persisted so the file exists for the
        // Settings screen to edit; failure to save isn't fatal here.
        settings = cardmesh::storage::AppSettings{};
        cardmesh::storage::Settings::save(*settings);
    }

    if (const auto exitCode = runSettingsCli(argc, argv, *settings)) {
        return *exitCode;
    }

    if (const auto exitCode = runSendCli(argc, argv, *settings)) {
        return *exitCode;
    }

    if (const auto exitCode = runContactCli(argc, argv, *settings)) {
        return *exitCode;
    }

    if (const auto exitCode = runMeshCoreChannelCli(argc, argv, *settings)) {
        return *exitCode;
    }

    lv_init();
    lv_lodepng_init();  // needed by DashboardScreen's imgfont and MapScreen's tiles

    lv_display_t* display = lv_linux_fbdev_create();
    lv_linux_fbdev_set_file(display, envOr("CARDMESH_FB_DEVICE", "/dev/fb0").c_str());

    // /dev/input/cardputer-zero-internal is a stable udev symlink to the
    // device's built-in keyboard (confirmed on real hardware to be
    // /dev/input/event3, which is not a stable index to hardcode directly).
    cardmesh::ui::EvdevKeyboard keyboard(
        envOr("CARDMESH_INPUT_DEVICE", "/dev/input/cardputer-zero-internal"));
    if (!keyboard.isOpen()) {
        std::cerr << "Warning: could not open input device; global shortcuts will not work.\n";
    }

    const std::filesystem::path stateDir =
        std::filesystem::path(std::getenv("HOME") != nullptr ? std::getenv("HOME") : ".") /
        ".local" / "state" / "cardmesh";
    std::error_code ec;
    std::filesystem::create_directories(stateDir / "tiles", ec);

    cardmesh::map::TileFetcher tileFetcher(cardmesh::map::TileCache(
        (stateDir / "tiles").string(), settings->tileServerTemplate,
        "CardMesh/" + std::string(cardmesh::kVersion) + " (+https://github.com/" +
            std::string(cardmesh::kGitHubRepo) + ")"));
    tileFetcher.start();

    cardmesh::storage::AppSettings mutableSettings = *settings;

    cardmesh::ui::DashboardModel model;
    cardmesh::ui::MapModel mapModel;
    cardmesh::ui::LoraMessagesModel loraMessages;
    cardmesh::ui::MeshMonitorMessagesModel relayMessagesModel;
    cardmesh::ui::MeshCoreMessagesModel meshCoreMessagesModel;
    cardmesh::ui::BootScreen boot;
    cardmesh::ui::HomeScreen home;
    home.setServiceEnabled(cardmesh::ui::HomeTile::Meshtastic, mutableSettings.meshtasticEnabled);
    home.setServiceEnabled(cardmesh::ui::HomeTile::MeshCore, mutableSettings.meshCoreEnabled);
    cardmesh::ui::SettingsScreen settingsScreen;
    cardmesh::ui::DashboardScreen dashboard(model);
    cardmesh::ui::MapScreen map(mapModel, tileFetcher);
    cardmesh::ui::LoraMessagesScreen messages(loraMessages);
    cardmesh::ui::MeshMonitorMessagesScreen relayMessages(relayMessagesModel);
    cardmesh::ui::MeshCoreMessagesScreen meshCoreMessages(meshCoreMessagesModel);

    // Independent of NetworkWorker/MeshMonitor by design -- both mesh paths
    // (REST-relayed and direct over the onboard LoRa hat) run concurrently.
    cardmesh::ui::MeshtasticWorker meshtasticWorker(mutableSettings, loraMessages, mapModel);
    meshtasticWorker.start();

    // MeshCoreWorker shares the single physical LoRa radio with
    // MeshtasticWorker (incompatible RF configs, so only one may own it at
    // a time) -- it starts only when the MeshCore screen is opened, and the
    // Dashboard loop below swaps ownership on entry/exit of that screen.
    cardmesh::ui::MeshCoreWorker meshCoreWorker(mutableSettings, meshCoreMessagesModel, mapModel);

    cardmesh::ui::NetworkWorker worker(*settings, model, mapModel, relayMessagesModel);
    // Feeds MeshMonitor's own channel list (and each channel's base64 PSK,
    // where exposed) into MeshtasticWorker so direct-LoRa decoding isn't
    // limited to the configured modem preset's public default-PSK channel.
    // A channel with no usable key (resolveChannelKey returns empty) is
    // skipped. The Primary channel's stored name is often empty --
    // MeshMonitor convention mirrors real Meshtastic firmware here -- so
    // it's substituted with the configured modem preset's name (see
    // storage::AppSettings::modemPreset, MeshtasticCrypto.h).
    worker.onChannelsUpdated = [&meshtasticWorker, &mutableSettings](const std::vector<cardmesh::models::Channel>& channels) {
        std::vector<cardmesh::mesh::KnownChannel> known;
        for (const auto& channel : channels) {
            auto key = cardmesh::mesh::resolveChannelKey(channel.psk);
            if (key.empty()) {
                continue;
            }
            cardmesh::mesh::KnownChannel entry;
            entry.name = channel.name.empty() ? cardmesh::mesh::modemPresetConfigName(mutableSettings.modemPreset)
                                               : channel.name;
            entry.key = std::move(key);
            known.push_back(std::move(entry));
        }
        meshtasticWorker.setChannels(std::move(known));
    };
    worker.start();

    cardmesh::update::UpdateModel updateModel;
    cardmesh::update::UpdateWorker updateWorker(updateModel, cardmesh::kGitHubRepo);
    updateWorker.start();
    if (mutableSettings.autoUpdateCheck) {
        updateWorker.checkNow();
    }

    // Fixed for the whole session: the 'S' key only changes the persisted
    // setting for the *next* launch, not the currently-running navigation
    // tree, so there's no need to re-check mutableSettings mid-session.
    const bool homeIsIconGrid = !mutableSettings.homeScreenIsDashboard;

    lv_screen_load(boot.screenObj());
    {
        const auto bootStart = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - bootStart < std::chrono::milliseconds(1500)) {
            const std::uint32_t sleepMs = lv_timer_handler();
            constexpr std::uint32_t kMaxSleepMs = 50;
            const std::uint32_t clampedSleepMs =
                (sleepMs > 0 && sleepMs <= kMaxSleepMs) ? sleepMs : kMaxSleepMs;
            std::this_thread::sleep_for(std::chrono::milliseconds(clampedSleepMs));
        }
    }

    ActiveScreen active = homeIsIconGrid ? ActiveScreen::Home : ActiveScreen::Dashboard;
    lv_screen_load(homeIsIconGrid ? home.screenObj() : dashboard.screenObj());
    std::fprintf(stderr, "[nav %6lldms t=%s] pid=%d boot -> %s\n", logMs(), threadTag().c_str(),
                 static_cast<int>(::getpid()), activeScreenName(active));

    // Centralizes the `active = ActiveScreen::X` assignment used throughout
    // this file's key-dispatch logic so every transition is logged the same
    // way (pid included, so a relaunch after a crash shows up as a new pid
    // rather than being confused with a continued process; timestamped so a
    // gap between this and the next heartbeat line shows whether the main
    // loop itself stalled, vs. just not changing screens).
    auto setActive = [&](ActiveScreen next) {
        std::fprintf(stderr, "[nav %6lldms t=%s] pid=%d %s -> %s\n", logMs(), threadTag().c_str(),
                     static_cast<int>(::getpid()), activeScreenName(active), activeScreenName(next));
        active = next;
    };

    // A short ESC/HOME tap can't tell itself apart from the first instant
    // of a long hold (see EvdevKeyboard.cpp), so rather than guess, it shows
    // this reminder instead of navigating -- the actual exit-to-system-Home
    // on a multi-second hold is handled by the compositor/launcher, outside
    // CardMesh entirely. Matches the CardputerZero app store's own wording.
    // lv_layer_top() stays on top across every lv_screen_load() call below,
    // so one object here works for every screen.
    lv_obj_t* homeHintToast = lv_label_create(lv_layer_top());
    lv_label_set_text(homeHintToast, "Hold ESC for 3s to exit.");
    lv_obj_set_style_bg_color(homeHintToast, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(homeHintToast, LV_OPA_80, 0);
    lv_obj_set_style_text_color(homeHintToast, lv_color_white(), 0);
    lv_obj_set_style_pad_all(homeHintToast, 6, 0);
    lv_obj_set_style_radius(homeHintToast, 4, 0);
    lv_obj_align(homeHintToast, LV_ALIGN_CENTER, 0, 0);
    lv_obj_add_flag(homeHintToast, LV_OBJ_FLAG_HIDDEN);
    std::chrono::steady_clock::time_point homeHintHideAt{};

    // Which channel each direct-LoRa screen currently sends on; cycled with
    // Left/Right when not composing (see PanLeft/PanRight below).
    // MeshMonitor-relayed sends use NetworkWorker's own primary-channel
    // detection instead (see NetworkWorker::pollOnce), so RelayMessages has
    // no channel picker.
    std::string selectedMeshtasticChannel = cardmesh::mesh::modemPresetConfigName(mutableSettings.modemPreset);
    std::string selectedMeshCoreChannel = "Public";

    auto cycleChannel = [](std::vector<std::string> names, const std::string& current, int direction) {
        if (names.empty()) {
            return current;
        }
        auto it = std::find(names.begin(), names.end(), current);
        std::size_t index = (it != names.end()) ? static_cast<std::size_t>(it - names.begin()) : 0;
        index = (index + names.size() + static_cast<std::size_t>(direction)) % names.size();
        return names[index];
    };

    // Shared by both the Home screen's tiles and the Dashboard's own
    // direct-protocol hotkeys ('C'/'K') -- idempotent, so it's safe to call
    // regardless of which worker was already running.
    auto enterMeshtastic = [&]() {
        std::fprintf(stderr, "[nav %6lldms t=%s] enterMeshtastic() enter\n", logMs(), threadTag().c_str());
        if (meshCoreWorker.isRunning()) {
            meshCoreWorker.stop();
        }
        if (!meshtasticWorker.isRunning()) {
            meshtasticWorker.start();
        }
        messages.setChannelName(selectedMeshtasticChannel);
        messages.setViewMode(cardmesh::ui::LoraViewMode::Chat);
        setActive(ActiveScreen::Messages);
        lv_screen_load(messages.screenObj());
        std::fprintf(stderr, "[nav %6lldms t=%s] enterMeshtastic() return\n", logMs(), threadTag().c_str());
    };
    auto enterMeshCore = [&]() {
        std::fprintf(stderr, "[nav %6lldms t=%s] enterMeshCore() enter\n", logMs(), threadTag().c_str());
        if (meshtasticWorker.isRunning()) {
            meshtasticWorker.stop();
        }
        if (!meshCoreWorker.isRunning()) {
            meshCoreWorker.start();
        }
        meshCoreMessages.setChannelName(selectedMeshCoreChannel);
        meshCoreMessages.setViewMode(cardmesh::ui::MeshCoreViewMode::Chat);
        setActive(ActiveScreen::MeshCore);
        lv_screen_load(meshCoreMessages.screenObj());
        std::fprintf(stderr, "[nav %6lldms t=%s] enterMeshCore() return\n", logMs(), threadTag().c_str());
    };
    // Shared by the global 'U' shortcut and the Settings screen's "Update"
    // row, so the two can't drift apart.
    auto triggerUpdateCheckOrInstall = [&]() {
        bool available = false;
        {
            std::lock_guard<std::mutex> lock(updateModel.mutex);
            available = updateModel.checked && updateModel.updateAvailable;
        }
        if (available) {
            updateWorker.installNow();
        } else {
            updateWorker.checkNow();
        }
    };

    auto enterSettings = [&]() {
        settingsScreen.setVersionText(cardmesh::kVersion);
        settingsScreen.setMeshtasticStatusText(meshtasticWorker.isRunning() ? "Active" : "Inactive");
        settingsScreen.setMeshCoreStatusText(meshCoreWorker.isRunning() ? "Active" : "Inactive");
        settingsScreen.renderValues(mutableSettings);
        setActive(ActiveScreen::Settings);
        lv_screen_load(settingsScreen.screenObj());
    };

    // Applies a text/int field edit (toggles are flipped immediately
    // elsewhere, never routed through here) and persists it right away,
    // same as every other settings change in this file.
    auto commitSettingsField = [&](cardmesh::ui::SettingsField field, const std::string& value) {
        switch (field) {
            case cardmesh::ui::SettingsField::Server:
                mutableSettings.server = value;
                break;
            case cardmesh::ui::SettingsField::Port:
                try {
                    mutableSettings.port = std::stoi(value);
                } catch (...) {
                    // invalid input (empty, non-numeric) -- keep the old port
                }
                break;
            case cardmesh::ui::SettingsField::Token:
                mutableSettings.apiToken = value;
                break;
            case cardmesh::ui::SettingsField::TileServer:
                mutableSettings.tileServerTemplate = value;
                break;
            case cardmesh::ui::SettingsField::OwnerShortName:
                mutableSettings.ownerShortName = value;
                break;
            case cardmesh::ui::SettingsField::OwnerLongName:
                mutableSettings.ownerLongName = value;
                break;
            case cardmesh::ui::SettingsField::MeshCoreDeviceName:
                mutableSettings.meshCoreDeviceName = value;
                break;
            case cardmesh::ui::SettingsField::HopLimit:
                try {
                    const int hopLimit = std::stoi(value);
                    if (hopLimit >= 0 && hopLimit <= 7) {
                        mutableSettings.hopLimit = static_cast<std::uint8_t>(hopLimit);
                    }
                } catch (...) {
                    // invalid input -- keep the old hop limit
                }
                break;
            case cardmesh::ui::SettingsField::FixedLatitude:
                try {
                    const double latitude = std::stod(value);
                    if (latitude >= -90.0 && latitude <= 90.0) {
                        mutableSettings.fixedLatitude = latitude;
                    }
                } catch (...) {
                    // invalid input -- keep the old latitude
                }
                break;
            case cardmesh::ui::SettingsField::FixedLongitude:
                try {
                    const double longitude = std::stod(value);
                    if (longitude >= -180.0 && longitude <= 180.0) {
                        mutableSettings.fixedLongitude = longitude;
                    }
                } catch (...) {
                    // invalid input -- keep the old longitude
                }
                break;
            default:
                break;  // Https/AutoUpdate/HomeIsDashboard are toggles, never reach here
        }
        cardmesh::storage::Settings::save(mutableSettings);
        settingsScreen.renderValues(mutableSettings);
    };

    // Composing is handled separately from the GlobalKey shortcut switch
    // below: while composing, every printable key is message text, not a
    // shortcut (typing 'm' must not open the Map). See EvdevKeyboard::poll
    // vs. pollText. Shared across both message screens -- `active` says
    // which one, since only one can be composing at a time.
    bool composing = false;
    std::string composeBuffer;
    // Which Settings field is being edited, meaningful only while
    // `composing` is true and `active == ActiveScreen::Settings`.
    cardmesh::ui::SettingsField editingSettingsField = cardmesh::ui::SettingsField::Server;
    // Nonzero while composing a direct (1:1) message from the Meshtastic
    // Nodes view (see LoraMessagesScreen::selectedNodeId) -- meaningful
    // only while `composing` is true and `active ==
    // ActiveScreen::Messages`; a normal channel compose session always
    // leaves this at 0. Reset to 0 on every path that ends or starts a
    // compose session so it never leaks into the next one.
    std::uint32_t pendingDirectNodeId = 0;
    auto hexNodeId = [](std::uint32_t id) {
        char buf[12];
        std::snprintf(buf, sizeof(buf), "%08x", id);
        return std::string(buf);
    };
    // Last updateModel.statusMessage rendered into the Settings screen's
    // Update row -- lets that per-tick poll skip re-rendering when nothing
    // changed, same pattern as DashboardScreen's own lastUpdateStatusLine_.
    std::string lastSettingsUpdateStatus;

    // Continuous once-a-second logging isn't appropriate for normal
    // production operation (disk writes forever, log spam) -- opt in with
    // CARDMESH_DEBUG_HEARTBEAT=1 when diagnosing a hang. The event-driven
    // [nav]/[worker] logs above stay on unconditionally since they only
    // fire on real transitions and are cheap and useful for crash triage.
    const bool debugHeartbeat = envOr("CARDMESH_DEBUG_HEARTBEAT", "") == "1";

    bool running = true;
    long long lastHeartbeatMs = logMs();
    while (running) {
        // A gap between consecutive heartbeat lines wider than the sleep
        // bound below means the main thread itself stalled somewhere in
        // this iteration (lv_timer_handler(), a key handler, or the
        // Dashboard/Map/Messages refresh calls) -- as opposed to a worker
        // thread being slow, which wouldn't affect this loop at all since
        // workers run on their own std::thread.
        if (debugHeartbeat) {
            const long long heartbeatNowMs = logMs();
            if (heartbeatNowMs - lastHeartbeatMs >= 1000) {
                std::fprintf(stderr, "[heartbeat %6lldms t=%s] pid=%d active=%s\n", heartbeatNowMs, threadTag().c_str(),
                             static_cast<int>(::getpid()), activeScreenName(active));
                lastHeartbeatMs = heartbeatNowMs;
            }
        }

        const std::uint32_t sleepMs = lv_timer_handler();

        {
            std::lock_guard<std::mutex> lock(updateModel.mutex);
            std::lock_guard<std::mutex> modelLock(model.mutex);
            model.updateStatusLine = updateModel.statusMessage;
        }

        if (active == ActiveScreen::Home) {
            bool meshMonitorConnected;
            {
                std::lock_guard<std::mutex> lock(model.mutex);
                meshMonitorConnected = model.connected;
            }
            home.refresh(meshtasticWorker.isRunning(), meshCoreWorker.isRunning(), meshMonitorConnected);
        } else if (active == ActiveScreen::Dashboard) {
            dashboard.refresh();
        } else if (active == ActiveScreen::Map) {
            map.refresh();
        } else if (active == ActiveScreen::Messages) {
            messages.refresh();
        } else if (active == ActiveScreen::MeshCore) {
            meshCoreMessages.refresh();
        } else if (active == ActiveScreen::Settings) {
            // The header's clock/battery/radio-dot poll on their own
            // 1-second cadence internally, same as HomeScreen::refresh().
            settingsScreen.refresh();
            // Everything else is static until the user edits/toggles it,
            // which already re-renders explicitly -- but the Update row
            // reflects updateModel, which changes asynchronously on its own
            // worker thread (see UpdateWorker::run), so it needs polling
            // same as Dashboard's updateStatusLine above.
            std::string statusMessage;
            {
                std::lock_guard<std::mutex> lock(updateModel.mutex);
                statusMessage = updateModel.statusMessage;
            }
            if (statusMessage != lastSettingsUpdateStatus) {
                lastSettingsUpdateStatus = statusMessage;
                settingsScreen.setUpdateStatusText(statusMessage.empty() ? "Not checked yet" : statusMessage);
                settingsScreen.renderValues(mutableSettings);
            }
        } else {
            relayMessages.refresh();
        }

        if (composing) {
            // Deliberately not a `continue` -- it would skip the sleep_for
            // at the bottom of this loop and busy-spin the CPU while typing.
            const cardmesh::ui::TextInputEvent textEvent = keyboard.pollText();
            if (!textEvent.isEmpty()) {
                if (textEvent.cancelPressed) {
                    composing = false;
                    composeBuffer.clear();
                    pendingDirectNodeId = 0;
                    if (active == ActiveScreen::Messages) messages.setComposing(false);
                    else if (active == ActiveScreen::MeshCore) meshCoreMessages.setComposing(false);
                    else if (active == ActiveScreen::Settings) settingsScreen.setEditing(false);
                    else relayMessages.setComposing(false);
                } else if (textEvent.enterPressed) {
                    if (active == ActiveScreen::Settings) {
                        commitSettingsField(editingSettingsField, composeBuffer);
                        settingsScreen.setEditing(false);
                    } else {
                        if (!composeBuffer.empty()) {
                            if (active == ActiveScreen::Messages && pendingDirectNodeId != 0) {
                                meshtasticWorker.sendDirectText(pendingDirectNodeId, selectedMeshtasticChannel,
                                                                composeBuffer);
                            } else if (active == ActiveScreen::Messages) {
                                meshtasticWorker.sendText(selectedMeshtasticChannel, composeBuffer);
                            } else if (active == ActiveScreen::MeshCore) {
                                meshCoreWorker.sendText(selectedMeshCoreChannel, composeBuffer);
                            } else {
                                worker.queueSendMessage(composeBuffer);
                            }
                        }
                        if (active == ActiveScreen::Messages) messages.setComposing(false);
                        else if (active == ActiveScreen::MeshCore) meshCoreMessages.setComposing(false);
                        else relayMessages.setComposing(false);
                    }
                    composing = false;
                    composeBuffer.clear();
                    pendingDirectNodeId = 0;
                } else {
                    if (textEvent.backspace && !composeBuffer.empty()) {
                        composeBuffer.pop_back();
                    }
                    composeBuffer += textEvent.chars;
                    if (active == ActiveScreen::Messages && pendingDirectNodeId != 0) {
                        // "DM !xxxxxxxx: " prefix inside the normal "> "
                        // compose line (see LoraMessagesScreen::
                        // setComposeText) -- no separate UI needed to show
                        // this is a direct message, not a channel one.
                        messages.setComposeText("DM !" + hexNodeId(pendingDirectNodeId) + ": " + composeBuffer);
                    } else if (active == ActiveScreen::Messages) {
                        messages.setComposeText(composeBuffer);
                    } else if (active == ActiveScreen::MeshCore) meshCoreMessages.setComposeText(composeBuffer);
                    else if (active == ActiveScreen::Settings) settingsScreen.setEditingText(composeBuffer);
                    else relayMessages.setComposeText(composeBuffer);
                }
            }
        } else {
        switch (keyboard.poll()) {
            case cardmesh::ui::GlobalKey::Refresh:
                worker.requestRefreshNow();
                break;
            case cardmesh::ui::GlobalKey::Quit:
                running = false;
                break;
            case cardmesh::ui::GlobalKey::ToggleMap:
                if (active == ActiveScreen::Dashboard) {
                    setActive(ActiveScreen::Map);
                    lv_screen_load(map.screenObj());
                }
                break;
            case cardmesh::ui::GlobalKey::ToggleRelayMessages:
                if (active == ActiveScreen::Dashboard) {
                    setActive(ActiveScreen::RelayMessages);
                    lv_screen_load(relayMessages.screenObj());
                }
                break;
            case cardmesh::ui::GlobalKey::ToggleMeshCore:
                if (active == ActiveScreen::Dashboard && mutableSettings.meshCoreEnabled) {
                    enterMeshCore();
                }
                break;
            case cardmesh::ui::GlobalKey::StartCompose:
                if (active == ActiveScreen::Home) {
                    switch (home.selected()) {
                        case cardmesh::ui::HomeTile::Meshtastic:
                            // Dimmed-but-still-selectable tile (see
                            // HomeScreen::setServiceEnabled) -- Enter is a
                            // no-op while disabled, not an error/toast.
                            if (mutableSettings.meshtasticEnabled) {
                                enterMeshtastic();
                            }
                            break;
                        case cardmesh::ui::HomeTile::MeshCore:
                            if (mutableSettings.meshCoreEnabled) {
                                enterMeshCore();
                            }
                            break;
                        case cardmesh::ui::HomeTile::MeshMonitor:
                            setActive(ActiveScreen::Dashboard);
                            lv_screen_load(dashboard.screenObj());
                            break;
                        case cardmesh::ui::HomeTile::Settings:
                            enterSettings();
                            break;
                    }
                } else if (active == ActiveScreen::Settings) {
                    const cardmesh::ui::SettingsField field = settingsScreen.selected();
                    const cardmesh::ui::SettingsFieldKind kind = cardmesh::ui::SettingsScreen::kindOf(field);
                    if (kind == cardmesh::ui::SettingsFieldKind::Toggle) {
                        switch (field) {
                            case cardmesh::ui::SettingsField::Https:
                                mutableSettings.https = !mutableSettings.https;
                                break;
                            case cardmesh::ui::SettingsField::AutoUpdate:
                                mutableSettings.autoUpdateCheck = !mutableSettings.autoUpdateCheck;
                                break;
                            case cardmesh::ui::SettingsField::HomeIsDashboard:
                                mutableSettings.homeScreenIsDashboard = !mutableSettings.homeScreenIsDashboard;
                                break;
                            case cardmesh::ui::SettingsField::MeshtasticEnabled:
                                mutableSettings.meshtasticEnabled = !mutableSettings.meshtasticEnabled;
                                home.setServiceEnabled(cardmesh::ui::HomeTile::Meshtastic, mutableSettings.meshtasticEnabled);
                                break;
                            case cardmesh::ui::SettingsField::MeshCoreEnabled:
                                mutableSettings.meshCoreEnabled = !mutableSettings.meshCoreEnabled;
                                home.setServiceEnabled(cardmesh::ui::HomeTile::MeshCore, mutableSettings.meshCoreEnabled);
                                break;
                            case cardmesh::ui::SettingsField::MeshCoreAutoAdvert:
                                mutableSettings.meshCoreAutoAdvert = !mutableSettings.meshCoreAutoAdvert;
                                break;
                            case cardmesh::ui::SettingsField::FixedPositionEnabled:
                                mutableSettings.fixedPositionEnabled = !mutableSettings.fixedPositionEnabled;
                                break;
                            default:
                                break;
                        }
                        cardmesh::storage::Settings::save(mutableSettings);
                        settingsScreen.renderValues(mutableSettings);
                    } else if (kind == cardmesh::ui::SettingsFieldKind::Cycle) {
                        if (field == cardmesh::ui::SettingsField::LoraRegion) {
                            mutableSettings.loraRegion = cardmesh::mesh::nextLoraRegion(mutableSettings.loraRegion);
                        } else if (field == cardmesh::ui::SettingsField::DeviceRole) {
                            mutableSettings.deviceRole = cardmesh::mesh::nextDeviceRole(mutableSettings.deviceRole);
                        } else if (field == cardmesh::ui::SettingsField::ModemPreset) {
                            mutableSettings.modemPreset = cardmesh::mesh::nextModemPreset(mutableSettings.modemPreset);
                        }
                        cardmesh::storage::Settings::save(mutableSettings);
                        settingsScreen.renderValues(mutableSettings);
                    } else if (kind == cardmesh::ui::SettingsFieldKind::Action) {
                        triggerUpdateCheckOrInstall();
                    } else if (kind == cardmesh::ui::SettingsFieldKind::Info) {
                        // Version is display-only -- nothing to do.
                    } else {
                        editingSettingsField = field;
                        composeBuffer = cardmesh::ui::SettingsScreen::editableValue(mutableSettings, field);
                        composing = true;
                        settingsScreen.setEditing(true);
                        settingsScreen.setEditingText(composeBuffer);
                    }
                } else if (active == ActiveScreen::Messages &&
                           messages.viewMode() == cardmesh::ui::LoraViewMode::Channels) {
                    // Picks the highlighted channel (see
                    // LoraMessagesScreen::selectedChannelName) and jumps
                    // back to Chat so the new send channel is immediately
                    // visible, same as picking a Settings field.
                    const std::string picked = messages.selectedChannelName();
                    if (!picked.empty()) {
                        selectedMeshtasticChannel = picked;
                        messages.setChannelName(selectedMeshtasticChannel);
                    }
                    messages.setViewMode(cardmesh::ui::LoraViewMode::Chat);
                } else if (active == ActiveScreen::Messages &&
                           messages.viewMode() == cardmesh::ui::LoraViewMode::Nodes) {
                    // Starts composing a direct (1:1) message to the
                    // highlighted node (see LoraMessagesScreen::
                    // selectedNodeId, MeshtasticWorker::sendDirectText) --
                    // jumps to Chat first so the compose line and existing
                    // conversation log are visible while typing, same as a
                    // normal channel compose session.
                    const std::uint32_t nodeId = messages.selectedNodeId();
                    if (nodeId != 0) {
                        pendingDirectNodeId = nodeId;
                        messages.setViewMode(cardmesh::ui::LoraViewMode::Chat);
                        composing = true;
                        composeBuffer.clear();
                        messages.setComposing(true);
                        messages.setComposeText("DM !" + hexNodeId(nodeId) + ": ");
                    }
                } else if ((active == ActiveScreen::Messages &&
                            messages.viewMode() == cardmesh::ui::LoraViewMode::Chat) ||
                           active == ActiveScreen::RelayMessages ||
                           (active == ActiveScreen::MeshCore &&
                            meshCoreMessages.viewMode() == cardmesh::ui::MeshCoreViewMode::Chat)) {
                    composing = true;
                    composeBuffer.clear();
                    pendingDirectNodeId = 0;
                    if (active == ActiveScreen::Messages) {
                        messages.setComposing(true);
                        messages.setComposeText("");
                    } else if (active == ActiveScreen::MeshCore) {
                        meshCoreMessages.setComposing(true);
                        meshCoreMessages.setComposeText("");
                    } else {
                        relayMessages.setComposing(true);
                        relayMessages.setComposeText("");
                    }
                }
                break;
            case cardmesh::ui::GlobalKey::Back:
                if (active == ActiveScreen::Map || active == ActiveScreen::Messages ||
                    active == ActiveScreen::RelayMessages || active == ActiveScreen::MeshCore ||
                    active == ActiveScreen::Settings) {
                    if (active == ActiveScreen::MeshCore) {
                        // Hand the radio back to direct Meshtastic.
                        meshCoreWorker.stop();
                        meshtasticWorker.start();
                    }
                    // Map/RelayMessages are only reachable from the
                    // Dashboard regardless of what's "home" (see
                    // ToggleMap/ToggleRelayMessages above), so they always
                    // return there; Messages/MeshCore/Settings return to
                    // whichever screen is actually home.
                    if ((active == ActiveScreen::Map || active == ActiveScreen::RelayMessages) ||
                        !homeIsIconGrid) {
                        setActive(ActiveScreen::Dashboard);
                        lv_screen_load(dashboard.screenObj());
                    } else {
                        setActive(ActiveScreen::Home);
                        lv_screen_load(home.screenObj());
                    }
                } else if (active == ActiveScreen::Dashboard && homeIsIconGrid) {
                    setActive(ActiveScreen::Home);
                    lv_screen_load(home.screenObj());
                }
                break;
            case cardmesh::ui::GlobalKey::PanUp:
                if (active == ActiveScreen::Map) {
                    map.panUp();
                } else if (active == ActiveScreen::Settings) {
                    settingsScreen.moveUp();
                } else if (active == ActiveScreen::Messages && messages.viewMode() == cardmesh::ui::LoraViewMode::Chat) {
                    // Channel cycling moved here from Left/Right (now the
                    // chevron-header view pager, see PanLeft/PanRight below)
                    // -- Up/Down were otherwise idle in Chat view.
                    selectedMeshtasticChannel = cycleChannel(meshtasticWorker.channelNames(), selectedMeshtasticChannel, -1);
                    messages.setChannelName(selectedMeshtasticChannel);
                } else if (active == ActiveScreen::Messages &&
                           messages.viewMode() == cardmesh::ui::LoraViewMode::Channels) {
                    // Moves the highlighted row in the Channels picker (see
                    // LoraMessagesScreen::moveChannelsCursor) -- Enter (see
                    // StartCompose below) picks it.
                    messages.moveChannelsCursor(-1);
                } else if (active == ActiveScreen::Messages &&
                           messages.viewMode() == cardmesh::ui::LoraViewMode::Nodes) {
                    // Moves the highlighted row in the Nodes picker (see
                    // LoraMessagesScreen::moveNodesCursor) -- Enter (see
                    // StartCompose above) starts a direct message to it.
                    messages.moveNodesCursor(-1);
                } else if (active == ActiveScreen::MeshCore &&
                           meshCoreMessages.viewMode() == cardmesh::ui::MeshCoreViewMode::Chat) {
                    selectedMeshCoreChannel = cycleChannel(meshCoreWorker.channelNames(), selectedMeshCoreChannel, -1);
                    meshCoreMessages.setChannelName(selectedMeshCoreChannel);
                }
                break;
            case cardmesh::ui::GlobalKey::PanDown:
                if (active == ActiveScreen::Map) {
                    map.panDown();
                } else if (active == ActiveScreen::Settings) {
                    settingsScreen.moveDown();
                } else if (active == ActiveScreen::Messages && messages.viewMode() == cardmesh::ui::LoraViewMode::Chat) {
                    selectedMeshtasticChannel = cycleChannel(meshtasticWorker.channelNames(), selectedMeshtasticChannel, 1);
                    messages.setChannelName(selectedMeshtasticChannel);
                } else if (active == ActiveScreen::Messages &&
                           messages.viewMode() == cardmesh::ui::LoraViewMode::Channels) {
                    messages.moveChannelsCursor(1);
                } else if (active == ActiveScreen::Messages &&
                           messages.viewMode() == cardmesh::ui::LoraViewMode::Nodes) {
                    messages.moveNodesCursor(1);
                } else if (active == ActiveScreen::MeshCore &&
                           meshCoreMessages.viewMode() == cardmesh::ui::MeshCoreViewMode::Chat) {
                    selectedMeshCoreChannel = cycleChannel(meshCoreWorker.channelNames(), selectedMeshCoreChannel, 1);
                    meshCoreMessages.setChannelName(selectedMeshCoreChannel);
                }
                break;
            case cardmesh::ui::GlobalKey::PanLeft:
                if (active == ActiveScreen::Map) {
                    map.panLeft();
                } else if (active == ActiveScreen::Home) {
                    home.moveLeft();
                } else if (active == ActiveScreen::Messages) {
                    // Chevron-header view pager (Chat/Chans/Nodes), same
                    // convention as SettingsScreen's own tabs -- see
                    // LoraMessagesScreen::prevView(). Channel cycling (the
                    // old Left/Right job) moved to Up/Down above.
                    messages.prevView();
                    if (messages.viewMode() == cardmesh::ui::LoraViewMode::Channels) {
                        messages.setKnownChannelNames(meshtasticWorker.channelNames());
                    }
                } else if (active == ActiveScreen::MeshCore) {
                    meshCoreMessages.prevView();
                } else if (active == ActiveScreen::Dashboard) {
                    setActive(ActiveScreen::RelayMessages);
                    lv_screen_load(relayMessages.screenObj());
                } else if (active == ActiveScreen::RelayMessages) {
                    setActive(ActiveScreen::Dashboard);
                    lv_screen_load(dashboard.screenObj());
                } else if (active == ActiveScreen::Settings) {
                    settingsScreen.prevTab();
                }
                break;
            case cardmesh::ui::GlobalKey::PanRight:
                if (active == ActiveScreen::Map) {
                    map.panRight();
                } else if (active == ActiveScreen::Home) {
                    home.moveRight();
                } else if (active == ActiveScreen::Messages) {
                    messages.nextView();
                    if (messages.viewMode() == cardmesh::ui::LoraViewMode::Channels) {
                        messages.setKnownChannelNames(meshtasticWorker.channelNames());
                    }
                } else if (active == ActiveScreen::MeshCore) {
                    meshCoreMessages.nextView();
                } else if (active == ActiveScreen::Dashboard) {
                    setActive(ActiveScreen::RelayMessages);
                    lv_screen_load(relayMessages.screenObj());
                } else if (active == ActiveScreen::RelayMessages) {
                    setActive(ActiveScreen::Dashboard);
                    lv_screen_load(dashboard.screenObj());
                } else if (active == ActiveScreen::Settings) {
                    settingsScreen.nextTab();
                }
                break;
            case cardmesh::ui::GlobalKey::ZoomIn:
                if (active == ActiveScreen::Map) map.zoomIn();
                break;
            case cardmesh::ui::GlobalKey::ZoomOut:
                if (active == ActiveScreen::Map) map.zoomOut();
                break;
            case cardmesh::ui::GlobalKey::CheckForUpdate:
                triggerUpdateCheckOrInstall();
                break;
            case cardmesh::ui::GlobalKey::ToggleAutoUpdate:
                mutableSettings.autoUpdateCheck = !mutableSettings.autoUpdateCheck;
                cardmesh::storage::Settings::save(mutableSettings);
                {
                    std::lock_guard<std::mutex> lock(updateModel.mutex);
                    updateModel.statusMessage =
                        mutableSettings.autoUpdateCheck ? "Auto-update: ON" : "Auto-update: OFF";
                }
                break;
            case cardmesh::ui::GlobalKey::OpenSettings:
                // From Home/Dashboard, a generic open -- keeps whatever tab
                // Settings' own tab cursor was last left on. From a specific
                // service screen, jump straight to that service's own tab
                // instead (see SettingsScreen::openTab) -- that's the whole
                // point of a *direct* shortcut from, say, the Meshtastic
                // chat screen.
                if (active == ActiveScreen::Home || active == ActiveScreen::Dashboard) {
                    enterSettings();
                } else if (active == ActiveScreen::Map || active == ActiveScreen::RelayMessages) {
                    enterSettings();
                    settingsScreen.openTab(cardmesh::ui::SettingsTab::MeshMonitor);
                } else if (active == ActiveScreen::Messages) {
                    enterSettings();
                    settingsScreen.openTab(cardmesh::ui::SettingsTab::Meshtastic);
                } else if (active == ActiveScreen::MeshCore) {
                    enterSettings();
                    settingsScreen.openTab(cardmesh::ui::SettingsTab::MeshCore);
                }
                break;
            case cardmesh::ui::GlobalKey::GoHome:
                // Works from anywhere, independent of whichever screen is
                // "home" at boot -- unlike Back, this always lands on the
                // icon grid itself, not the Dashboard.
                if (active != ActiveScreen::Home) {
                    if (active == ActiveScreen::MeshCore) {
                        // Hand the radio back to direct Meshtastic, same as Back.
                        meshCoreWorker.stop();
                        meshtasticWorker.start();
                    }
                    setActive(ActiveScreen::Home);
                    lv_screen_load(home.screenObj());
                }
                break;
            case cardmesh::ui::GlobalKey::ShowHomeHint:
                lv_obj_clear_flag(homeHintToast, LV_OBJ_FLAG_HIDDEN);
                homeHintHideAt = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                break;
            case cardmesh::ui::GlobalKey::None:
                break;
        }
        }

        if (!lv_obj_has_flag(homeHintToast, LV_OBJ_FLAG_HIDDEN) &&
            std::chrono::steady_clock::now() >= homeHintHideAt) {
            lv_obj_add_flag(homeHintToast, LV_OBJ_FLAG_HIDDEN);
        }
        // lv_timer_handler() can return LV_NO_TIMER_READY (UINT32_MAX) when no
        // LVGL timer has pending work; treating that as a literal sleep
        // duration would block the loop (and keyboard/network polling) for
        // ~49 days. Cap the delay so this loop keeps running regardless.
        constexpr std::uint32_t kMaxSleepMs = 50;
        const std::uint32_t clampedSleepMs =
            (sleepMs > 0 && sleepMs <= kMaxSleepMs) ? sleepMs : kMaxSleepMs;
        std::this_thread::sleep_for(std::chrono::milliseconds(clampedSleepMs));
    }

    tileFetcher.stop();
    worker.stop();
    meshtasticWorker.stop();
    meshCoreWorker.stop();
    updateWorker.stop();
    return EXIT_SUCCESS;
}
