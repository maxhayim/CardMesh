#pragma once

#include <atomic>
#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "LoraMessagesModel.h"
#include "MapModel.h"
#include "lora/LoraRadio.h"
#include "mesh/MeshPacketCodec.h"
#include "storage/Settings.h"

namespace cardmesh::ui {

// Drives CardMesh's direct-LoRa path on a background thread: brings up the
// SX1262 hat, listens for and decrypts/decodes real Meshtastic packets on
// known channels, and sends outgoing text messages. Fully independent of
// NetworkWorker/MeshMonitor -- both mesh paths run concurrently, by design
// (see the project's "both meshes active at the same time" requirement).
// Only the map is shared (see MapModel::replaceSourceNodes); messages stay
// in this worker's own LoraMessagesModel.
class MeshtasticWorker {
public:
    // `settings` is read for/written with loraNodeNum (generated once on
    // first start() if still 0, then persisted via storage::Settings::save
    // so it's stable across runs) -- the caller owns its lifetime and must
    // keep it alive for as long as this worker exists.
    MeshtasticWorker(storage::AppSettings& settings, LoraMessagesModel& messages, MapModel& mapModel);
    ~MeshtasticWorker();

    MeshtasticWorker(const MeshtasticWorker&) = delete;
    MeshtasticWorker& operator=(const MeshtasticWorker&) = delete;

    void start();
    void stop();
    bool isRunning() const { return running_; }

    // Replaces the set of channels this node will decrypt/decode traffic
    // for and can send on. Always includes the configured modem preset's
    // public default-PSK Primary channel in addition to whatever is passed
    // here (see storage::AppSettings::modemPreset), so general mesh traffic
    // is visible even with no real channel credentials configured.
    void setChannels(std::vector<mesh::KnownChannel> channels);

    // Queues an outgoing text message; sent from the worker thread on its
    // next idle tick. Returns false only if the named channel isn't known.
    bool sendText(const std::string& channelName, const std::string& text);

    // Queues an outgoing direct (1:1) text message to a specific node --
    // real "classic" Meshtastic DM semantics: still encrypted with the
    // named channel's own shared PSK (same as a broadcast send), just
    // addressed (PacketHeader::to) to one node instead of
    // PacketHeader::kBroadcast. Unlike MeshCoreWorker::sendDirectText,
    // there's no separate contact/public-key system to manage -- any node
    // this worker has already heard from (see LoraNodeEntry, the Nodes
    // view) can be messaged directly with no setup. Returns false only if
    // the named channel isn't known.
    bool sendDirectText(std::uint32_t nodeId, const std::string& channelName, const std::string& text);

    // Names of every channel this node currently knows (for a channel
    // picker UI) -- same data as channelsSnapshot(), just the names and
    // public to callers outside the worker thread.
    std::vector<std::string> channelNames();

private:
    void run();
    void sendNext();
    void sendNodeInfo();
    void sendPosition();
    void sendTelemetry();
    void pollIncoming();
    void handleDecodedPacket(const mesh::DecodedPacket& decoded, float rssi, float snr);
    // Flood-relay: rebroadcasts `frame` (decrementing its hop limit) when
    // settings_.deviceRole is Router/Repeater and it hasn't been relayed
    // before -- see MeshtasticWorker.cpp for the real behavior this models.
    void maybeRelay(const std::vector<std::uint8_t>& frame);

    std::vector<mesh::KnownChannel> channelsSnapshot();
    const mesh::KnownChannel* findChannel(const std::string& name, const std::vector<mesh::KnownChannel>& channels);

    lora::LoraRadio radio_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    storage::AppSettings& settings_;
    // Process-lifetime clock for the uptime_seconds field in sendTelemetry()
    // -- there's no persisted/real device boot time to read, so this is
    // "how long this worker has been running," same convention real
    // Meshtastic firmware uses (its own uptime since the MCU booted).
    const std::chrono::steady_clock::time_point startTime_ = std::chrono::steady_clock::now();

    std::mutex channelsMutex_;
    std::vector<mesh::KnownChannel> channels_;

    struct OutgoingMessage {
        std::string channelName;
        std::string text;
        // mesh::PacketHeader::kBroadcast for a normal channel send, or a
        // specific node number for sendDirectText().
        std::uint32_t toNode = mesh::PacketHeader::kBroadcast;
    };
    std::mutex outgoingMutex_;
    std::deque<OutgoingMessage> outgoingQueue_;

    // Bounded FIFO of (from, id) pairs already relayed, so a packet heard
    // multiple times (echoed by other relays, or simply received twice)
    // isn't rebroadcast more than once -- worker-thread-only, same as
    // heardPositions_/heardNodes_ below. See maybeRelay().
    static constexpr std::size_t kRelayHistorySize = 64;
    std::deque<std::pair<std::uint32_t, std::uint32_t>> recentlyRelayed_;

    std::map<std::uint32_t, MapNodeEntry> heardPositions_;  // worker-thread-only, not shared directly
    std::map<std::uint32_t, LoraNodeEntry> heardNodes_;  // worker-thread-only; published to messages_.nodes
    void publishNodesSnapshot();

    LoraMessagesModel& messages_;
    MapModel& mapModel_;
};

}  // namespace cardmesh::ui
