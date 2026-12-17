#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "MapModel.h"
#include "MeshCoreMessagesModel.h"
#include "lora/LoraRadio.h"
#include "mesh/MeshCoreCrypto.h"
#include "mesh/MeshCorePacketCodec.h"
#include "storage/Settings.h"

namespace cardmesh::ui {

// Drives CardMesh's direct MeshCore path on a background thread: brings up
// the SX1262 hat with MeshCore's own RF parameters (915MHz/BW250/SF10,
// distinct from Meshtastic's), and sends/receives GRP_TXT messages on known
// channels (just "Public" by default -- see KnownMeshCoreChannel).
//
// MeshCoreWorker and MeshtasticWorker both need exclusive ownership of the
// single physical LoRa radio (incompatible RF configs), so only one may be
// start()ed at a time -- the caller (ui_main.cpp) enforces this via a
// manual toggle, stopping whichever is running before starting the other.
class MeshCoreWorker {
public:
    MeshCoreWorker(storage::AppSettings& settings, MeshCoreMessagesModel& messages, MapModel& mapModel);
    ~MeshCoreWorker();

    MeshCoreWorker(const MeshCoreWorker&) = delete;
    MeshCoreWorker& operator=(const MeshCoreWorker&) = delete;

    void start();
    void stop();
    bool isRunning() const { return running_; }

    // Replaces the set of known channels; always includes "Public" in
    // addition to whatever is passed here, mirroring MeshtasticWorker's
    // setChannels -- see KnownMeshCoreChannel for why there's normally
    // nothing else to add yet.
    void setChannels(std::vector<mesh::KnownMeshCoreChannel> channels);

    // Queues an outgoing GRP_TXT message on the named channel; sent from
    // the worker thread on its next idle tick. Returns false only if the
    // named channel isn't known.
    bool sendText(const std::string& channelName, const std::string& text);

    // Queues an outgoing direct (1:1, non-group) TXT_MSG to a known
    // contact (storage::AppSettings::meshCoreContacts), encrypted via
    // ed25519KeyExchange against that contact's public key; sent from the
    // worker thread on its next idle tick. Returns false if no contact by
    // that name exists (or its stored public key isn't a valid 64-hex-char
    // value).
    bool sendDirectText(const std::string& contactName, const std::string& text);

    // Names of every channel this node currently knows (for a channel
    // picker UI).
    std::vector<std::string> channelNames();

    // Suppresses the on-boot/periodic identity-advert broadcast entirely --
    // for ui_main.cpp's one-shot `cardmesh --send` CLI path, which
    // constructs a short-lived worker per invocation. Without this, every
    // single `--send meshcore` call looked like a fresh boot and sent a
    // second packet (the advert) immediately after the requested text,
    // crowding the channel right when the one message that mattered needed
    // to get through cleanly. Must be called before start(). The
    // interactive on-device app never calls this -- its worker is
    // long-lived, so the advert is exactly what makes this node's identity
    // visible to the rest of the mesh.
    void setSuppressAdvert(bool suppress) { suppressAdvert_ = suppress; }

private:
    void run();
    void sendNext();
    void sendNextDirect();
    void sendAdvert();
    void pollIncoming();
    // Populates channels_ from settings_.meshCoreChannels (manual-entry
    // channel configs, see storage::MeshCoreChannelConfig) -- called once
    // from start(), the MeshCore equivalent of Meshtastic's
    // onChannelsUpdated callback, just without a live feed to re-trigger
    // it from.
    void loadChannelsFromSettings();
    // Flood-relay: rebroadcasts a received packet (appending one hop to its
    // path) when settings_.deviceRole is Router/Repeater and it hasn't been
    // relayed before -- see MeshCoreWorker.cpp for the real behavior this
    // models (mirrors MeshtasticWorker::maybeRelay's role, adapted to
    // MeshCore's path-based routing instead of a hop-limit counter).
    void maybeRelay(const mesh::MeshCoreRawPacket& raw);
    // Records a just-sent packet's dedup hash (see maybeRelay) so that if a
    // neighbor relays it back to us, we recognize it as already-seen rather
    // than relaying our own packet again.
    void rememberSentForDedup(std::uint8_t header, const std::vector<std::uint8_t>& payload);
    std::string deviceName() const;

    // Loads this node's Ed25519 identity from settings_.meshCoreIdentitySeedHex,
    // generating and persisting a new one on first use (same pattern as
    // MeshtasticWorker's loraNodeNum generation). Called from start(), on
    // the caller's thread, before the worker thread begins -- see start().
    void ensureIdentity();

    std::vector<mesh::KnownMeshCoreChannel> channelsSnapshot();
    const mesh::KnownMeshCoreChannel* findChannel(const std::string& name,
                                                   const std::vector<mesh::KnownMeshCoreChannel>& channels);

    lora::LoraRadio radio_;
    std::thread thread_;
    std::atomic<bool> running_{false};

    std::mutex channelsMutex_;
    std::vector<mesh::KnownMeshCoreChannel> channels_;

    struct OutgoingMessage {
        std::string channelName;
        std::string text;
    };
    std::mutex outgoingMutex_;
    std::deque<OutgoingMessage> outgoingQueue_;

    // peerPublicKey is resolved from the contact name at enqueue time
    // (under the current settings_ snapshot), not re-looked-up when sent.
    struct OutgoingDirectMessage {
        std::uint8_t peerPublicKey[32] = {0};
        std::string contactName;
        std::string text;
    };
    std::deque<OutgoingDirectMessage> outgoingDirectQueue_;  // guarded by outgoingMutex_, same as outgoingQueue_

    storage::AppSettings& settings_;
    MeshCoreMessagesModel& messages_;
    MapModel& mapModel_;

    std::map<std::string, MeshCoreNodeEntry> heardSenders_;  // worker-thread-only; published to messages_.nodes
    void publishNodesSnapshot();

    // Senders with a known position, keyed by advert name (MeshCore's
    // identity has no map-friendly numeric id the way Meshtastic's
    // nodeNum is) -- republished to mapModel_ on every advert carrying a
    // position, same pattern as MeshtasticWorker::heardPositions_.
    std::map<std::string, MapNodeEntry> heardPositions_;

    // Bounded FIFO of dedup hashes (see maybeRelay/rememberSentForDedup) --
    // worker-thread-only, same as heardSenders_ above.
    static constexpr std::size_t kRelayHistorySize = 64;
    std::deque<std::uint64_t> recentlyRelayed_;

    // This node's MeshCore identity (see ensureIdentity) -- identitySeed_ is
    // the private signing key, never sent anywhere; identityPublicKey_ is
    // the derived public key broadcast in a PAYLOAD_TYPE_ADVERT packet.
    std::uint8_t identitySeed_[32] = {0};
    std::uint8_t identityPublicKey_[32] = {0};
    bool suppressAdvert_ = false;
};

}  // namespace cardmesh::ui
