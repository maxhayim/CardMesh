#include "MeshCoreWorker.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <random>
#include <sstream>

#include "mesh/DeviceRole.h"
#include "mesh/Ed25519.h"
#include "mesh/LoraRegions.h"
#include "mesh/MeshCoreCrypto.h"
#include "mesh/MeshCorePacketCodec.h"

namespace cardmesh::ui {

namespace {

using cardmesh::mesh::KnownMeshCoreChannel;
using cardmesh::mesh::LoraRegion;

// Real MeshCore community-suggested radio presets (api.meshcore.nz/api/v1/
// config, config.suggested_radio_settings.entries, checked 2026-12-16) --
// NOT Meshtastic's region table (see the long comment on frequencyMhz
// below for why that was already tried and failed on real hardware).
// Deliberately only covers LoraRegion values with a real, unambiguous
// documented MeshCore preset:
//   - US: "USA" (910.525/SF7/BW62.5/CR5) -- matches the previous hardcoded
//     default exactly, so existing US deployments see no change.
//   - Eu433: "EU 433MHz (Narrow)" (433.650/SF8/BW62.5/CR8).
//   - Eu868: "EU/UK (Narrow)" (869.618/SF8/BW62.5/CR8) -- the general
//     EU/UK entry, not one of the several single-country variants
//     (Netherlands/Portugal/Hungary/Slovakia/Switzerland/Czech Republic)
//     the API also lists, which are too specific to pick among blindly.
//   - Thailand: "Thailand" (921.0/SF7/BW62.5/CR5).
//   - Singapore923 (the region GitHub issue #6 asked about, for
//     Indonesia's 920-923MHz allocation): MeshCore has no "Singapore" or
//     "Indonesia" preset at all. Reusing the "Thailand" preset instead --
//     921.0MHz falls inside both bands' allocation, and it's the nearest
//     real documented preset, not an invented one -- but this is a
//     reasoned substitution, not an official entry for this region.
//   - Brazil902: "Brazil" (923.125/SF8/BW62.5/CR8).
// Australia/NZ (LoraRegion::Anz/Anz433/NewZealand865) are deliberately
// EXCLUDED even though the API lists several Australia/NZ presets --
// there are 5 Australia variants and 2 NZ variants with meaningfully
// different SF/BW/CR, and picking the wrong one risks repeating the exact
// "total silence" failure the US/Canada preset comment below describes.
// Every other region falls back to the "USA" preset (kDefaultPreset),
// unchanged from CardMesh's previous always-US behavior for them -- a
// fallback, not a guess at that region's real preset.
struct MeshCoreRegionPreset {
    float frequencyMhz;
    float bandwidthKhz;
    int spreadingFactor;
    int codingRate;
};

constexpr MeshCoreRegionPreset kDefaultPreset{910.525f, 62.5f, 7, 5};  // "USA"

MeshCoreRegionPreset meshCoreRegionPreset(LoraRegion region) {
    switch (region) {
        case LoraRegion::US:
            return kDefaultPreset;
        case LoraRegion::Eu433:
            return MeshCoreRegionPreset{433.650f, 62.5f, 8, 8};
        case LoraRegion::Eu868:
            return MeshCoreRegionPreset{869.618f, 62.5f, 8, 8};
        case LoraRegion::Thailand:
        case LoraRegion::Singapore923:
            return MeshCoreRegionPreset{921.0f, 62.5f, 7, 5};
        case LoraRegion::Brazil902:
            return MeshCoreRegionPreset{923.125f, 62.5f, 8, 8};
        default:
            return kDefaultPreset;
    }
}

// See MeshtasticWorker.cpp's identical helpers.
long long nowMs() {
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

std::string threadTag() {
    std::ostringstream oss;
    oss << std::this_thread::get_id();
    return oss.str();
}

// Prefers /dev/urandom (the real Linux CSPRNG) for identity key material --
// unlike loraNodeNum (just a wire-protocol address, not a secret), this
// seed is an actual Ed25519 private key, so std::random_device's
// implementation-defined quality isn't good enough by itself. Falls back
// to mt19937 (same approach as MeshtasticWorker's randomU32) only if
// /dev/urandom can't be opened at all.
void fillRandomBytes(std::uint8_t* out, std::size_t length) {
    std::ifstream urandom("/dev/urandom", std::ios::binary);
    if (urandom) {
        urandom.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(length));
        if (static_cast<std::size_t>(urandom.gcount()) == length) {
            return;
        }
    }
    static std::random_device rd;
    static std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(0, 255);
    for (std::size_t i = 0; i < length; ++i) {
        out[i] = static_cast<std::uint8_t>(dist(gen));
    }
}

std::string hexEncode(const std::uint8_t* data, std::size_t length) {
    static const char* kHexDigits = "0123456789abcdef";
    std::string out;
    out.reserve(length * 2);
    for (std::size_t i = 0; i < length; ++i) {
        out += kHexDigits[data[i] >> 4];
        out += kHexDigits[data[i] & 0x0F];
    }
    return out;
}

int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return c - 'A' + 10;
}

void hexDecode32(const std::string& hex, std::uint8_t out[32]) {
    for (int i = 0; i < 32; ++i) {
        out[i] = static_cast<std::uint8_t>((hexNibble(hex[i * 2]) << 4) | hexNibble(hex[i * 2 + 1]));
    }
}

void hexDecode16(const std::string& hex, std::uint8_t out[16]) {
    for (int i = 0; i < 16; ++i) {
        out[i] = static_cast<std::uint8_t>((hexNibble(hex[i * 2]) << 4) | hexNibble(hex[i * 2 + 1]));
    }
}

KnownMeshCoreChannel makePublicChannel() {
    KnownMeshCoreChannel channel;
    channel.name = "Public";
    std::copy(std::begin(cardmesh::mesh::kMeshCorePublicChannelSecret),
              std::end(cardmesh::mesh::kMeshCorePublicChannelSecret), channel.secret);
    return channel;
}

// Splits a decoded "<senderName>: <text>" body into its two parts. MeshCore
// always prefixes group text with the sender name and ": ", per the
// firmware's own send-side formatting.
void splitSenderAndText(const std::string& body, std::string& senderName, std::string& text) {
    const auto pos = body.find(": ");
    if (pos == std::string::npos) {
        senderName = "?";
        text = body;
        return;
    }
    senderName = body.substr(0, pos);
    text = body.substr(pos + 2);
}

// Dedup key for flood-relay (see MeshCoreWorker::maybeRelay): hashes the
// header byte + payload only, deliberately excluding the path -- the path
// grows at every hop, but the same original transmission must still dedup
// against itself no matter how many times it's been relayed. Not
// cryptographic; this only needs to avoid accidental collisions between
// distinct real packets, not resist a deliberate attack. FNV-1a 64-bit.
std::uint64_t meshCoreDedupHash(std::uint8_t header, const std::uint8_t* payload, std::size_t payloadLength) {
    std::uint64_t hash = 1469598103934665603ull;  // FNV offset basis
    auto mix = [&hash](std::uint8_t b) {
        hash ^= b;
        hash *= 1099511628211ull;  // FNV prime
    };
    mix(header);
    for (std::size_t i = 0; i < payloadLength; ++i) {
        mix(payload[i]);
    }
    return hash;
}

std::uint32_t relayJitterMs() {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<std::uint32_t> dist(20, 200);
    return dist(gen);
}

}  // namespace

MeshCoreWorker::MeshCoreWorker(storage::AppSettings& settings, MeshCoreMessagesModel& messages, MapModel& mapModel)
    : settings_(settings), messages_(messages), mapModel_(mapModel) {
    channels_.push_back(makePublicChannel());
}

MeshCoreWorker::~MeshCoreWorker() { stop(); }

void MeshCoreWorker::start() {
    if (running_.exchange(true)) {
        std::fprintf(stderr, "[worker %6lldms t=%s] MeshCoreWorker::start() ignored, already running\n", nowMs(), threadTag().c_str());
        return;
    }
    std::fprintf(stderr, "[worker %6lldms t=%s] MeshCoreWorker::start()\n", nowMs(), threadTag().c_str());
    ensureIdentity();
    loadChannelsFromSettings();
    // See MeshtasticWorker::start() -- run() can finish and clear running_
    // on its own without stop() ever being called, leaving thread_ still
    // joinable; move-assigning a new thread into it would then call
    // std::terminate() and abort the whole process.
    if (thread_.joinable()) {
        thread_.join();
    }
    thread_ = std::thread(&MeshCoreWorker::run, this);
}

void MeshCoreWorker::stop() {
    // See MeshtasticWorker::stop() -- run() can clear running_ itself on a
    // failed radio_.begin(), so gating the join on exchange(false) can skip
    // it and leave thread_ joinable, which aborts the process when this
    // object is later destroyed. Always join if there's something to join.
    std::fprintf(stderr, "[worker %6lldms t=%s] MeshCoreWorker::stop() (joinable=%d)\n", nowMs(), threadTag().c_str(), thread_.joinable());
    running_ = false;
    if (thread_.joinable()) {
        thread_.join();
    }
    std::fprintf(stderr, "[worker %6lldms t=%s] MeshCoreWorker::stop() joined cleanly\n", nowMs(), threadTag().c_str());
}

void MeshCoreWorker::loadChannelsFromSettings() {
    // Unlike Meshtastic (whose channels are fed live from MeshMonitor's
    // REST API, see ui_main.cpp's onChannelsUpdated), MeshCore has no such
    // feed -- settings_.meshCoreChannels (manual entry only, see
    // storage::MeshCoreChannelConfig) is read once here at start(), not
    // re-applied live if edited mid-session. "Public" is always added by
    // setChannels() itself regardless of what's passed in.
    std::vector<KnownMeshCoreChannel> known;
    for (const auto& config : settings_.meshCoreChannels) {
        if (config.secretHex.size() != 32) {
            continue;  // malformed entry (not 16 bytes hex-encoded) -- skip rather than decode garbage
        }
        KnownMeshCoreChannel channel;
        channel.name = config.name;
        hexDecode16(config.secretHex, channel.secret);
        known.push_back(channel);
    }
    setChannels(std::move(known));
}

void MeshCoreWorker::setChannels(std::vector<KnownMeshCoreChannel> channels) {
    std::lock_guard<std::mutex> lock(channelsMutex_);
    channels_ = std::move(channels);
    channels_.push_back(makePublicChannel());
}

bool MeshCoreWorker::sendText(const std::string& channelName, const std::string& text) {
    if (findChannel(channelName, channelsSnapshot()) == nullptr) {
        return false;
    }
    std::lock_guard<std::mutex> lock(outgoingMutex_);
    outgoingQueue_.push_back({channelName, text});
    return true;
}

bool MeshCoreWorker::sendDirectText(const std::string& contactName, const std::string& text) {
    for (const auto& contact : settings_.meshCoreContacts) {
        if (contact.name != contactName || contact.publicKeyHex.size() != 64) {
            continue;
        }
        OutgoingDirectMessage outgoing;
        hexDecode32(contact.publicKeyHex, outgoing.peerPublicKey);
        outgoing.contactName = contactName;
        outgoing.text = text;
        std::lock_guard<std::mutex> lock(outgoingMutex_);
        outgoingDirectQueue_.push_back(std::move(outgoing));
        return true;
    }
    return false;
}

std::vector<KnownMeshCoreChannel> MeshCoreWorker::channelsSnapshot() {
    std::lock_guard<std::mutex> lock(channelsMutex_);
    return channels_;
}

std::vector<std::string> MeshCoreWorker::channelNames() {
    std::vector<std::string> names;
    for (const auto& channel : channelsSnapshot()) {
        names.push_back(channel.name);
    }
    return names;
}

const KnownMeshCoreChannel* MeshCoreWorker::findChannel(const std::string& name,
                                                         const std::vector<KnownMeshCoreChannel>& channels) {
    for (const auto& channel : channels) {
        if (channel.name == name) {
            return &channel;
        }
    }
    return nullptr;
}

// This device's MeshCore display name: user-configurable
// (settings.meshCoreDeviceName -- a separate setting from Meshtastic's
// ownerShortName/ownerLongName, see Settings.h) with a fallback to the
// project's original hardcoded default.
std::string MeshCoreWorker::deviceName() const {
    return settings_.meshCoreDeviceName.empty() ? "CP0M5" : settings_.meshCoreDeviceName;
}

void MeshCoreWorker::ensureIdentity() {
    if (settings_.meshCoreIdentitySeedHex.size() == 64) {
        hexDecode32(settings_.meshCoreIdentitySeedHex, identitySeed_);
    } else {
        fillRandomBytes(identitySeed_, 32);
        settings_.meshCoreIdentitySeedHex = hexEncode(identitySeed_, 32);
        storage::Settings::save(settings_);
    }
    cardmesh::mesh::ed25519CreateKeypair(identitySeed_, identityPublicKey_);
}

void MeshCoreWorker::run() {
    using namespace std::chrono_literals;

    cardmesh::lora::RadioParams params;
    // MeshCore has no firmware-enforced per-region table -- its app-side
    // "preset" system (community-suggested settings served from
    // api.meshcore.nz/api/v1/config) lets each node pick one by hand, and
    // the firmware's own hardcoded build default (platformio.ini:
    // LORA_FREQ=869.618/LORA_BW=62.5/LORA_SF=8) is EU-only besides. An
    // earlier version of this code reused Meshtastic's region-frequency
    // math instead (a 250kHz-wide slot in the US915 band) -- a guess that
    // was never actually validated against a real MeshCore device until a
    // cross-device test failed to receive anything (the bandwidth alone,
    // 62.5kHz vs. that 250kHz, was wide enough to explain total silence on
    // its own). That regression is why meshCoreRegionPreset() above only
    // covers regions with a real, unambiguous documented preset instead of
    // computing one -- every other region still falls back to the exact
    // "USA" values this code previously hardcoded unconditionally, now
    // actually wired to settings_.loraRegion instead of ignoring it.
    const MeshCoreRegionPreset preset = meshCoreRegionPreset(settings_.loraRegion);
    params.frequencyMhz = preset.frequencyMhz;
    params.bandwidthKhz = preset.bandwidthKhz;
    params.spreadingFactor = preset.spreadingFactor;
    params.codingRate = preset.codingRate;
    params.syncWord = 0x12;                // RADIOLIB_SX126X_SYNC_WORD_PRIVATE -- unverified against real MeshCore, unchanged
    params.outputPowerDbm = 20;            // LORA_TX_POWER -- unverified against real MeshCore, unchanged
    params.preambleSymbols = 16;           // companion_radio's begin() call -- unverified against real MeshCore, unchanged
    params.tcxoVoltage = 3.0f;
    params.currentLimitMa = 140.0f;

    const bool ok = radio_.begin(params);
    std::fprintf(stderr, "[worker %6lldms t=%s] MeshCoreWorker::run() radio_.begin() -> %s\n", nowMs(), threadTag().c_str(), ok ? "ok" : radio_.diagnostics().c_str());
    {
        std::lock_guard<std::mutex> lock(messages_.mutex);
        messages_.radioReady = ok;
        messages_.statusMessage = ok ? "MESHCORE: READY" : ("MESHCORE: FAILED - " + radio_.diagnostics());
    }
    if (!ok) {
        running_ = false;
        std::fprintf(stderr, "[worker %6lldms t=%s] MeshCoreWorker::run() exiting (begin failed)\n", nowMs(), threadTag().c_str());
        return;
    }
    radio_.startReceive();

    // Broadcast this node's identity (PAYLOAD_TYPE_ADVERT) right away and
    // then periodically, same cadence and reasoning as MeshtasticWorker's
    // NodeInfo broadcast -- without it, this device never announces its
    // MeshCore public key to the mesh at all.
    constexpr auto kAdvertInterval = 15min;
    auto lastAdvert = std::chrono::steady_clock::now() - kAdvertInterval;

    while (running_) {
        bool sentSomething = false;
        {
            std::lock_guard<std::mutex> lock(outgoingMutex_);
            sentSomething = !outgoingQueue_.empty();
        }
        if (sentSomething) {
            sendNext();
        }
        bool sentDirect = false;
        {
            std::lock_guard<std::mutex> lock(outgoingMutex_);
            sentDirect = !outgoingDirectQueue_.empty();
        }
        if (sentDirect) {
            sendNextDirect();
        }
        const auto now = std::chrono::steady_clock::now();
        if (!suppressAdvert_ && settings_.meshCoreAutoAdvert && now - lastAdvert >= kAdvertInterval) {
            sendAdvert();
            lastAdvert = now;
        }
        pollIncoming();
        std::this_thread::sleep_for(100ms);
    }

    radio_.shutdown();
}

void MeshCoreWorker::sendAdvert() {
    const auto timestamp = static_cast<std::uint32_t>(std::time(nullptr));
    // Fixed position (settings_.fixedPositionEnabled/fixedLatitude/
    // fixedLongitude) is shared with Meshtastic's own sendPosition() -- one
    // physical device, one location -- but MeshCore has no separate
    // position payload type; it rides along in the advert's app-data (see
    // encodeMeshCoreAdvert's ADV_LATLON_MASK handling) instead.
    const auto payload = cardmesh::mesh::encodeMeshCoreAdvert(identityPublicKey_, identitySeed_, timestamp,
                                                               deviceName(), settings_.fixedPositionEnabled,
                                                               settings_.fixedLatitude, settings_.fixedLongitude);
    const auto frame = cardmesh::mesh::encodeMeshCoreFloodPacket(cardmesh::mesh::kMeshCorePayloadTypeAdvert, payload);
    radio_.send(frame.data(), frame.size());
    radio_.startReceive();
    rememberSentForDedup(frame[0], payload);
}

void MeshCoreWorker::sendNext() {
    OutgoingMessage outgoing;
    {
        std::lock_guard<std::mutex> lock(outgoingMutex_);
        if (outgoingQueue_.empty()) {
            return;
        }
        outgoing = outgoingQueue_.front();
        outgoingQueue_.pop_front();
    }

    const auto channels = channelsSnapshot();
    const KnownMeshCoreChannel* channel = findChannel(outgoing.channelName, channels);
    if (channel == nullptr) {
        return;  // channel was removed by a setChannels() call since this was queued
    }

    const std::string& text = outgoing.text;
    const std::string name = deviceName();
    const auto timestamp = static_cast<std::uint32_t>(std::time(nullptr));
    const auto groupTextPayload =
        cardmesh::mesh::encodeMeshCoreGroupText(channel->secret, name, text, timestamp);
    const auto frame = cardmesh::mesh::encodeMeshCoreFloodPacket(cardmesh::mesh::kMeshCorePayloadTypeGrpTxt, groupTextPayload);

    const bool sent = radio_.send(frame.data(), frame.size());
    radio_.startReceive();
    if (sent) {
        rememberSentForDedup(frame[0], groupTextPayload);
    }

    if (sent) {
        MeshCoreMessageEntry entry;
        entry.senderName = name;
        entry.text = text;
        entry.timestamp = static_cast<std::int64_t>(timestamp);
        entry.outgoing = true;

        std::lock_guard<std::mutex> lock(messages_.mutex);
        messages_.messages.push_back(std::move(entry));
    }
}

void MeshCoreWorker::sendNextDirect() {
    OutgoingDirectMessage outgoing;
    {
        std::lock_guard<std::mutex> lock(outgoingMutex_);
        if (outgoingDirectQueue_.empty()) {
            return;
        }
        outgoing = outgoingDirectQueue_.front();
        outgoingDirectQueue_.pop_front();
    }

    const auto timestamp = static_cast<std::uint32_t>(std::time(nullptr));
    const auto payload = cardmesh::mesh::encodeMeshCoreDirectText(outgoing.peerPublicKey, identitySeed_,
                                                                    identityPublicKey_, outgoing.text, timestamp);
    const auto frame = cardmesh::mesh::encodeMeshCoreFloodPacket(cardmesh::mesh::kMeshCorePayloadTypeTxtMsg, payload);

    const bool sent = radio_.send(frame.data(), frame.size());
    radio_.startReceive();
    if (sent) {
        rememberSentForDedup(frame[0], payload);
    }

    if (sent) {
        MeshCoreMessageEntry entry;
        entry.senderName = deviceName();  // "from" for our own outgoing entry, same convention as sendNext()
        entry.text = outgoing.text;
        entry.timestamp = static_cast<std::int64_t>(timestamp);
        entry.outgoing = true;

        std::lock_guard<std::mutex> lock(messages_.mutex);
        messages_.messages.push_back(std::move(entry));
    }
}

void MeshCoreWorker::pollIncoming() {
    std::vector<std::uint8_t> packet;
    float rssi = 0.0f;
    float snr = 0.0f;
    if (!radio_.poll(&packet, &rssi, &snr)) {
        return;
    }

    cardmesh::mesh::MeshCoreRawPacket raw;
    if (!cardmesh::mesh::decodeMeshCoreRawPacket(packet.data(), packet.size(), raw)) {
        return;
    }

    // Relay decisions happen regardless of payload type -- a real flood
    // router forwards advert/txt/group traffic alike, whether or not it can
    // decrypt it.
    maybeRelay(raw);

    if (raw.payloadType() == cardmesh::mesh::kMeshCorePayloadTypeAdvert) {
        cardmesh::mesh::DecodedMeshCoreAdvert advert;
        if (!cardmesh::mesh::decodeMeshCoreAdvert(raw.payload.data(), raw.payload.size(), advert)) {
            return;  // malformed -- never trust length/flags blindly
        }
        if (advert.name.empty()) {
            return;  // no way to show this sender in the Nodes view without a name
        }
        MeshCoreNodeEntry& node = heardSenders_[advert.name];
        node.senderName = advert.name;
        node.lastHeardAt = static_cast<std::int64_t>(std::time(nullptr));
        node.rssi = rssi;
        node.snr = snr;
        node.hasPosition = advert.hasPosition;
        node.latitude = advert.latitude;
        node.longitude = advert.longitude;
        publishNodesSnapshot();

        if (advert.hasPosition) {
            MapNodeEntry entry;
            entry.id = advert.name;
            entry.name = advert.name;
            entry.latitude = advert.latitude;
            entry.longitude = advert.longitude;
            heardPositions_[advert.name] = entry;

            std::vector<MapNodeEntry> current;
            current.reserve(heardPositions_.size());
            for (const auto& [name, nodeEntry] : heardPositions_) {
                current.push_back(nodeEntry);
            }
            mapModel_.replaceSourceNodes(MapNodeSource::DirectMeshCore, std::move(current));
        }
        return;
    }
    if (raw.payloadType() == cardmesh::mesh::kMeshCorePayloadTypeTxtMsg) {
        // Try every known contact's public key -- decodeMeshCoreDirectText
        // rejects on a mismatched dest/src hash byte before attempting the
        // MAC/decrypt, same cheap-reject shape as the GRP_TXT path below.
        cardmesh::mesh::DecodedMeshCoreDirectText decoded;
        std::string senderName;
        bool matched = false;
        for (const auto& contact : settings_.meshCoreContacts) {
            if (contact.publicKeyHex.size() != 64) {
                continue;
            }
            std::uint8_t peerKey[32];
            hexDecode32(contact.publicKeyHex, peerKey);
            if (cardmesh::mesh::decodeMeshCoreDirectText(peerKey, identitySeed_, identityPublicKey_, raw.payload.data(),
                                                          raw.payload.size(), decoded)) {
                matched = true;
                senderName = contact.name;
                break;
            }
        }
        if (!matched) {
            return;  // not addressed to us, or from an unknown contact
        }

        MeshCoreMessageEntry entry;
        entry.senderName = senderName;
        entry.text = decoded.text;
        entry.timestamp = static_cast<std::int64_t>(decoded.timestamp);
        entry.outgoing = false;
        entry.rssi = rssi;
        entry.snr = snr;

        {
            MeshCoreNodeEntry& node = heardSenders_[entry.senderName];
            node.senderName = entry.senderName;
            node.lastHeardAt = entry.timestamp;
            node.rssi = rssi;
            node.snr = snr;
        }
        {
            std::lock_guard<std::mutex> lock(messages_.mutex);
            messages_.messages.push_back(entry);
        }
        publishNodesSnapshot();
        return;
    }
    if (raw.payloadType() != cardmesh::mesh::kMeshCorePayloadTypeGrpTxt) {
        return;  // not a channel/direct text message; ignore (adverts, acks, etc. not yet supported)
    }

    // Try every known channel's secret -- decodeMeshCoreGroupText rejects
    // on a mismatched channel hash (the payload's first byte) before even
    // attempting the MAC/decrypt, so this is cheap even with several
    // channels known.
    cardmesh::mesh::DecodedMeshCoreGroupText decoded;
    bool matched = false;
    for (const auto& channel : channelsSnapshot()) {
        if (cardmesh::mesh::decodeMeshCoreGroupText(channel.secret, raw.payload.data(), raw.payload.size(), decoded)) {
            matched = true;
            break;
        }
    }
    if (!matched) {
        return;  // not on any known channel, or MAC failed
    }

    MeshCoreMessageEntry entry;
    splitSenderAndText(decoded.body, entry.senderName, entry.text);
    entry.timestamp = static_cast<std::int64_t>(decoded.timestamp);
    entry.outgoing = false;
    entry.rssi = rssi;
    entry.snr = snr;

    {
        MeshCoreNodeEntry& node = heardSenders_[entry.senderName];
        node.senderName = entry.senderName;
        node.lastHeardAt = entry.timestamp;
        node.rssi = rssi;
        node.snr = snr;
    }

    {
        std::lock_guard<std::mutex> lock(messages_.mutex);
        messages_.messages.push_back(entry);
    }
    publishNodesSnapshot();
}

void MeshCoreWorker::maybeRelay(const cardmesh::mesh::MeshCoreRawPacket& raw) {
    if (!cardmesh::mesh::deviceRoleRelays(settings_.deviceRole)) {
        return;  // plain Client: never relays, only ever sends its own traffic
    }

    const std::uint64_t dedupHash = meshCoreDedupHash(raw.header, raw.payload.data(), raw.payload.size());
    if (std::find(recentlyRelayed_.begin(), recentlyRelayed_.end(), dedupHash) != recentlyRelayed_.end()) {
        return;  // already relayed (or originated) this exact packet -- avoid flood loops
    }
    recentlyRelayed_.push_back(dedupHash);
    if (recentlyRelayed_.size() > kRelayHistorySize) {
        recentlyRelayed_.pop_front();
    }

    const auto relayFrame =
        cardmesh::mesh::prepareMeshCoreRelayFrame(raw, identityPublicKey_, sizeof(identityPublicKey_));
    if (relayFrame.empty()) {
        return;  // path already full -- can't relay further
    }

    // Same simplified contention-window approximation as
    // MeshtasticWorker::maybeRelay -- see its comment for why this isn't a
    // full CSMA implementation.
    std::this_thread::sleep_for(std::chrono::milliseconds(relayJitterMs()));

    radio_.send(relayFrame.data(), relayFrame.size());
    radio_.startReceive();
}

void MeshCoreWorker::rememberSentForDedup(std::uint8_t header, const std::vector<std::uint8_t>& payload) {
    const std::uint64_t dedupHash = meshCoreDedupHash(header, payload.data(), payload.size());
    recentlyRelayed_.push_back(dedupHash);
    if (recentlyRelayed_.size() > kRelayHistorySize) {
        recentlyRelayed_.pop_front();
    }
}

void MeshCoreWorker::publishNodesSnapshot() {
    std::vector<MeshCoreNodeEntry> current;
    current.reserve(heardSenders_.size());
    for (const auto& [senderName, entry] : heardSenders_) {
        current.push_back(entry);
    }
    std::sort(current.begin(), current.end(),
              [](const MeshCoreNodeEntry& a, const MeshCoreNodeEntry& b) { return a.lastHeardAt > b.lastHeardAt; });

    std::lock_guard<std::mutex> lock(messages_.mutex);
    messages_.nodes = std::move(current);
}

}  // namespace cardmesh::ui
