#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace cardmesh::ui {

struct MeshCoreMessageEntry {
    std::string senderName;  // decoded from "<senderName>: <text>", or "?" if absent
    std::string text;
    std::int64_t timestamp = 0;
    bool outgoing = false;
    float rssi = 0.0f;
    float snr = 0.0f;
};

// One sender this worker has directly heard a GRP_TXT message from -- for
// the Nodes view. MeshCore adverts/node discovery aren't decoded yet (see
// MeshCoreWorker::pollIncoming, which only handles GRP_TXT), so a node is
// only known here once it has actually sent a channel message; there's no
// equivalent of LoraNodeEntry::hasPosition since no position packet type is
// decoded for MeshCore at all yet.
struct MeshCoreNodeEntry {
    std::string senderName;
    std::int64_t lastHeardAt = 0;
    float rssi = 0.0f;
    float snr = 0.0f;
    // From the sender's own advert app-data (see mesh::decodeMeshCoreAdvert)
    // -- a manually-entered fixed position on their end, same no-GPS
    // caveat as this device's own fixedPositionEnabled. false/0/0 if their
    // advert never set the lat/lon flag.
    bool hasPosition = false;
    double latitude = 0.0;
    double longitude = 0.0;
};

// Shared state written by MeshCoreWorker (background thread) and read by
// the UI thread. Kept separate from LoraMessagesModel -- direct MeshCore
// and direct Meshtastic are different protocols over the same radio, never
// merged, and (since only one can own the physical radio at a time) never
// both populated live at once.
struct MeshCoreMessagesModel {
    std::mutex mutex;

    bool radioReady = false;
    std::string statusMessage = "MESHCORE: STARTING";
    std::vector<MeshCoreMessageEntry> messages;

    // Every sender heard from directly, newest-first (see MeshCoreWorker::
    // pollIncoming) -- for the Nodes view.
    std::vector<MeshCoreNodeEntry> nodes;
};

}  // namespace cardmesh::ui
