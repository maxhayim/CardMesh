#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace cardmesh::ui {

struct LoraMessageEntry {
    std::string channelName;
    std::uint32_t fromNode = 0;
    std::uint32_t toNode = 0;
    std::string text;
    std::int64_t timestamp = 0;
    bool outgoing = false;
    float rssi = 0.0f;
    float snr = 0.0f;
};

// One node this worker has directly heard a packet from (any portnum, not
// just Position) -- for the Nodes view. There's no NodeInfo (portnum 4)
// decoding yet, so there's no friendly long/short name here, just the
// numeric ID every packet already carries; `hasPosition` tracks whether a
// Position packet has also been seen from this node, for MapModel cross-
// reference, without duplicating lat/lon here too.
struct LoraNodeEntry {
    std::uint32_t nodeId = 0;
    std::int64_t lastHeardAt = 0;
    float rssi = 0.0f;
    float snr = 0.0f;
    bool hasPosition = false;
    // From that node's own Telemetry broadcast (see MeshtasticWorker::
    // handleDecodedPacket's kTelemetryApp branch) -- -1 means "never sent
    // telemetry" (or sent telemetry with no battery_level field), not
    // "battery at 0%". uptimeSeconds has no such sentinel since 0 is itself
    // a valid just-booted value; it's only meaningful once a Telemetry
    // packet has actually been seen, same as the other fields here that
    // start zeroed until real data arrives.
    int batteryPercent = -1;
    std::int64_t uptimeSeconds = 0;
};

// Shared state written by MeshtasticWorker (background thread) and read by
// the UI thread. Kept separate from MeshMonitor's own message list (see
// DashboardModel) -- messages seen directly over the LoRa hat are a
// distinct source from ones relayed through the MeshMonitor server, by
// design (the two mesh paths are not merged).
struct LoraMessagesModel {
    std::mutex mutex;

    bool radioReady = false;
    std::string statusMessage = "LORA: STARTING";
    std::vector<LoraMessageEntry> messages;

    // Every node heard from directly, newest-first (see MeshtasticWorker::
    // handleDecodedPacket) -- for the Nodes view, separate from `messages`
    // since a node can be "heard" via a packet that never produces a chat
    // entry (e.g. Position).
    std::vector<LoraNodeEntry> nodes;
};

}  // namespace cardmesh::ui
