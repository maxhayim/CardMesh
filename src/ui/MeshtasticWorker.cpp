#include "MeshtasticWorker.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <random>
#include <sstream>
#include <utility>

#include "hardware/HardwareStatus.h"
#include "mesh/ChannelKey.h"
#include "mesh/DeviceRole.h"
#include "mesh/LoraRegions.h"
#include "mesh/MeshtasticCrypto.h"
#include "mesh/ModemPresets.h"
#include "mesh/Protobuf.h"
#include "storage/Settings.h"

namespace cardmesh::ui {

namespace {

using cardmesh::mesh::DecodedPacket;
using cardmesh::mesh::KnownChannel;
using cardmesh::mesh::PacketHeader;

std::uint32_t randomU32() {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<std::uint32_t> dist;
    return dist(gen);
}

// Matches ui_main.cpp's logMs() -- both start their own clock at first use,
// so timestamps are only meaningful for ordering lines from the SAME
// process, which is all these diagnostics need.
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

// Printable, not semantic (there's no portable "is this the main thread"
// check) -- but consistent within one run, so two log lines sharing this
// value ran on the same thread, which is what matters for telling "the
// worker thread is slow" apart from "the calling (likely main) thread
// blocked inside start()/stop()".
std::string threadTag() {
    std::ostringstream oss;
    oss << std::this_thread::get_id();
    return oss.str();
}

// Avoid 0 (reserved/"unset") and the broadcast address for a node's own identity.
std::uint32_t generateNodeNum() {
    std::uint32_t id;
    do {
        id = randomU32();
    } while (id == 0 || id == PacketHeader::kBroadcast);
    return id;
}

// The Primary channel for whichever modem preset is configured (see
// storage::AppSettings::modemPreset) -- named after the preset itself,
// same as real Meshtastic's own default channel naming convention, with
// the same public default PSK.
KnownChannel makePrimaryChannel(cardmesh::mesh::ModemPreset preset) {
    KnownChannel channel;
    channel.name = cardmesh::mesh::modemPresetConfigName(preset);
    channel.key = cardmesh::mesh::expandDefaultPsk(1);
    return channel;
}

// Real Meshtastic's own convention for a node with no owner short name set:
// the last 4 hex digits of its node number (NodeDB::installDefaultDeviceState).
std::string defaultShortName(std::uint32_t nodeNum) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%04x", nodeNum & 0xFFFFu);
    return buf;
}

constexpr std::uint32_t kTextMessageApp = 1;
constexpr std::uint32_t kPositionApp = 3;
constexpr std::uint32_t kNodeInfoApp = 4;
constexpr std::uint32_t kTelemetryApp = 67;

}  // namespace

MeshtasticWorker::MeshtasticWorker(storage::AppSettings& settings, LoraMessagesModel& messages, MapModel& mapModel)
    : settings_(settings), messages_(messages), mapModel_(mapModel) {
    channels_.push_back(makePrimaryChannel(settings_.modemPreset));
}

MeshtasticWorker::~MeshtasticWorker() { stop(); }

void MeshtasticWorker::start() {
    if (running_.exchange(true)) {
        std::fprintf(stderr, "[worker %6lldms t=%s] MeshtasticWorker::start() ignored, already running\n", nowMs(), threadTag().c_str());
        return;
    }
    std::fprintf(stderr, "[worker %6lldms t=%s] MeshtasticWorker::start()\n", nowMs(), threadTag().c_str());
    if (settings_.loraNodeNum == 0) {
        settings_.loraNodeNum = generateNodeNum();
        storage::Settings::save(settings_);
    }
    // run() can finish and clear running_ on its own (radio_.begin() failing
    // fast) without anyone ever calling stop() in between -- if that
    // happened, thread_ is still joinable from the previous run, and
    // move-assigning a new std::thread into an already-joinable thread_
    // calls std::terminate() and aborts the whole process. Confirmed live:
    // this is exactly what crashed when re-entering a screen whose worker's
    // last begin() had failed fast.
    if (thread_.joinable()) {
        thread_.join();
    }
    thread_ = std::thread(&MeshtasticWorker::run, this);
}

void MeshtasticWorker::stop() {
    // Don't gate the join on running_: run() clears running_ itself when
    // radio_.begin() fails (see below), so by the time stop() is next
    // called running_ may already be false even though thread_ is still
    // joinable. Destroying a joinable std::thread calls std::terminate()
    // and aborts the whole process -- always join whatever's left instead
    // of relying on the exchange() to tell us there's something to join.
    std::fprintf(stderr, "[worker %6lldms t=%s] MeshtasticWorker::stop() (joinable=%d)\n", nowMs(), threadTag().c_str(), thread_.joinable());
    running_ = false;
    if (thread_.joinable()) {
        thread_.join();
    }
    std::fprintf(stderr, "[worker %6lldms t=%s] MeshtasticWorker::stop() joined cleanly\n", nowMs(), threadTag().c_str());
}

void MeshtasticWorker::setChannels(std::vector<KnownChannel> channels) {
    std::lock_guard<std::mutex> lock(channelsMutex_);
    channels_ = std::move(channels);
    channels_.push_back(makePrimaryChannel(settings_.modemPreset));
}

bool MeshtasticWorker::sendText(const std::string& channelName, const std::string& text) {
    if (findChannel(channelName, channelsSnapshot()) == nullptr) {
        return false;
    }
    std::lock_guard<std::mutex> lock(outgoingMutex_);
    outgoingQueue_.push_back({channelName, text, PacketHeader::kBroadcast});
    return true;
}

bool MeshtasticWorker::sendDirectText(std::uint32_t nodeId, const std::string& channelName, const std::string& text) {
    if (findChannel(channelName, channelsSnapshot()) == nullptr) {
        return false;
    }
    std::lock_guard<std::mutex> lock(outgoingMutex_);
    outgoingQueue_.push_back({channelName, text, nodeId});
    return true;
}

std::vector<KnownChannel> MeshtasticWorker::channelsSnapshot() {
    std::lock_guard<std::mutex> lock(channelsMutex_);
    return channels_;
}

std::vector<std::string> MeshtasticWorker::channelNames() {
    std::vector<std::string> names;
    for (const auto& channel : channelsSnapshot()) {
        names.push_back(channel.name);
    }
    return names;
}

const KnownChannel* MeshtasticWorker::findChannel(const std::string& name, const std::vector<KnownChannel>& channels) {
    for (const auto& channel : channels) {
        if (channel.name == name) {
            return &channel;
        }
    }
    return nullptr;
}

void MeshtasticWorker::run() {
    using namespace std::chrono_literals;

    const cardmesh::mesh::ModemPreset preset = settings_.modemPreset;
    cardmesh::lora::RadioParams params;
    params.bandwidthKhz = cardmesh::mesh::modemPresetBandwidthKhz(preset);
    params.spreadingFactor = cardmesh::mesh::modemPresetSpreadingFactor(preset);
    params.codingRate = cardmesh::mesh::modemPresetCodingRate(preset);
    params.frequencyMhz = cardmesh::mesh::loraRegionPrimaryFrequencyMhzForPreset(
        settings_.loraRegion, cardmesh::mesh::modemPresetConfigName(preset), params.bandwidthKhz);
    params.syncWord = 0x2b;         // Meshtastic's public sync word (RadioLibInterface.h)
    params.outputPowerDbm = 20;     // conservative default; US915 allows up to 30
    params.preambleSymbols = 8;     // non-wideLora default (preambleLengthDefault)
    params.tcxoVoltage = 3.0f;
    params.currentLimitMa = 140.0f;

    const bool ok = radio_.begin(params);
    std::fprintf(stderr, "[worker %6lldms t=%s] MeshtasticWorker::run() radio_.begin() -> %s\n", nowMs(), threadTag().c_str(), ok ? "ok" : radio_.diagnostics().c_str());
    {
        std::lock_guard<std::mutex> lock(messages_.mutex);
        messages_.radioReady = ok;
        messages_.statusMessage = ok ? "LORA: READY" : ("LORA: FAILED - " + radio_.diagnostics());
    }
    if (!ok) {
        running_ = false;
        std::fprintf(stderr, "[worker %6lldms t=%s] MeshtasticWorker::run() exiting (begin failed)\n", nowMs(), threadTag().c_str());
        return;
    }
    radio_.startReceive();

    // Broadcast NodeInfo right away (real Meshtastic sends owner info on
    // boot) and then periodically, so this node's name propagates to
    // anyone listening without waiting -- `lastNodeInfo` starts far enough
    // in the past that the first run() iteration sends immediately.
    constexpr auto kNodeInfoInterval = 15min;
    auto lastNodeInfo = std::chrono::steady_clock::now() - kNodeInfoInterval;
    // Same immediate-then-periodic pattern as NodeInfo above. Position only
    // ever fires when fixedPositionEnabled is set (see sendPosition) --
    // there's no GPS on this hardware, so without a manually-entered
    // position there's nothing honest to broadcast. 30min for telemetry
    // matches real Meshtastic firmware's own default device-metrics
    // interval (longer than NodeInfo/position since it changes more
    // slowly).
    constexpr auto kPositionInterval = 15min;
    auto lastPosition = std::chrono::steady_clock::now() - kPositionInterval;
    constexpr auto kTelemetryInterval = 30min;
    auto lastTelemetry = std::chrono::steady_clock::now() - kTelemetryInterval;

    while (running_) {
        bool sentSomething = false;
        {
            std::lock_guard<std::mutex> lock(outgoingMutex_);
            sentSomething = !outgoingQueue_.empty();
        }
        if (sentSomething) {
            sendNext();
        }
        const auto now = std::chrono::steady_clock::now();
        if (now - lastNodeInfo >= kNodeInfoInterval) {
            sendNodeInfo();
            lastNodeInfo = now;
        }
        if (settings_.fixedPositionEnabled && now - lastPosition >= kPositionInterval) {
            sendPosition();
            lastPosition = now;
        }
        if (now - lastTelemetry >= kTelemetryInterval) {
            sendTelemetry();
            lastTelemetry = now;
        }
        pollIncoming();
        std::this_thread::sleep_for(100ms);
    }

    radio_.shutdown();
}

void MeshtasticWorker::sendNext() {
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
    const KnownChannel* channel = findChannel(outgoing.channelName, channels);
    if (channel == nullptr) {
        return;
    }

    const std::uint32_t packetId = randomU32();
    auto frame = cardmesh::mesh::encodePacket(settings_.loraNodeNum, outgoing.toNode, packetId, *channel,
                                              /*TEXT_MESSAGE_APP=*/1,
                                              reinterpret_cast<const std::uint8_t*>(outgoing.text.data()),
                                              outgoing.text.size(), settings_.hopLimit);

    const bool sent = radio_.send(frame.data(), frame.size());
    radio_.startReceive();

    if (sent) {
        LoraMessageEntry entry;
        entry.channelName = outgoing.channelName;
        entry.fromNode = settings_.loraNodeNum;
        entry.toNode = outgoing.toNode;
        entry.text = outgoing.text;
        entry.timestamp = static_cast<std::int64_t>(std::time(nullptr));
        entry.outgoing = true;

        std::lock_guard<std::mutex> lock(messages_.mutex);
        messages_.messages.push_back(std::move(entry));
    }
}

void MeshtasticWorker::sendNodeInfo() {
    const auto channels = channelsSnapshot();
    if (channels.empty()) {
        return;
    }
    // makePrimaryChannel() is always appended last, by both the constructor
    // and setChannels() -- channels.back() is therefore always the Primary
    // channel for the configured modem preset, same as real Meshtastic only
    // ever sending NodeInfo on its Primary channel.
    const KnownChannel& channel = channels.back();

    char idBuf[12];
    std::snprintf(idBuf, sizeof(idBuf), "!%08x", settings_.loraNodeNum);

    cardmesh::mesh::pb::UserMessage user;
    user.id = idBuf;
    user.longName = settings_.ownerLongName.empty() ? "MTMX CP0M5" : settings_.ownerLongName;
    user.shortName = settings_.ownerShortName.empty() ? defaultShortName(settings_.loraNodeNum) : settings_.ownerShortName;
    user.role = cardmesh::mesh::deviceRoleMeshtasticWireValue(settings_.deviceRole);
    const std::vector<std::uint8_t> payload = cardmesh::mesh::pb::encodeUser(user);

    const std::uint32_t packetId = randomU32();
    auto frame = cardmesh::mesh::encodePacket(settings_.loraNodeNum, PacketHeader::kBroadcast, packetId, channel,
                                              kNodeInfoApp, payload.data(), payload.size(), settings_.hopLimit);

    radio_.send(frame.data(), frame.size());
    radio_.startReceive();
}

void MeshtasticWorker::sendPosition() {
    const auto channels = channelsSnapshot();
    if (channels.empty()) {
        return;
    }
    const KnownChannel& channel = channels.back();  // Primary, same as sendNodeInfo()

    const std::vector<std::uint8_t> payload =
        cardmesh::mesh::pb::encodePosition(settings_.fixedLatitude, settings_.fixedLongitude);

    const std::uint32_t packetId = randomU32();
    auto frame = cardmesh::mesh::encodePacket(settings_.loraNodeNum, PacketHeader::kBroadcast, packetId, channel,
                                              kPositionApp, payload.data(), payload.size(), settings_.hopLimit);

    radio_.send(frame.data(), frame.size());
    radio_.startReceive();
}

void MeshtasticWorker::sendTelemetry() {
    const auto channels = channelsSnapshot();
    if (channels.empty()) {
        return;
    }
    const KnownChannel& channel = channels.back();  // Primary, same as sendNodeInfo()

    // Only reports what this hardware can actually read (see
    // HardwareStatus.h) -- voltage/channel_utilization/air_util_tx have no
    // real source here and are left unset rather than fabricated (see
    // pb::TelemetryMessage).
    cardmesh::mesh::pb::TelemetryMessage telemetry;
    const cardmesh::hardware::BatteryStatus battery = cardmesh::hardware::readBatteryStatus();
    if (battery.percent >= 0) {
        telemetry.hasBatteryLevel = true;
        telemetry.batteryLevel = static_cast<std::uint32_t>(battery.percent);
    }
    telemetry.hasUptimeSeconds = true;
    telemetry.uptimeSeconds = static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - startTime_).count());
    const std::vector<std::uint8_t> payload = cardmesh::mesh::pb::encodeTelemetry(telemetry);
    if (payload.empty()) {
        return;
    }

    const std::uint32_t packetId = randomU32();
    auto frame = cardmesh::mesh::encodePacket(settings_.loraNodeNum, PacketHeader::kBroadcast, packetId, channel,
                                              kTelemetryApp, payload.data(), payload.size(), settings_.hopLimit);

    radio_.send(frame.data(), frame.size());
    radio_.startReceive();
}

void MeshtasticWorker::pollIncoming() {
    std::vector<std::uint8_t> packet;
    float rssi = 0.0f;
    float snr = 0.0f;
    if (!radio_.poll(&packet, &rssi, &snr)) {
        return;
    }

    // Relay decisions happen at the header level, before (and regardless
    // of) whether this node can decrypt the packet's channel -- a real flood
    // router forwards traffic for channels it has no key for, since routing
    // doesn't require reading the payload.
    maybeRelay(packet);

    DecodedPacket decoded;
    const auto channels = channelsSnapshot();
    if (!cardmesh::mesh::decodePacket(packet.data(), packet.size(), channels, decoded)) {
        return;  // not from a channel we know, or malformed
    }
    handleDecodedPacket(decoded, rssi, snr);
}

void MeshtasticWorker::maybeRelay(const std::vector<std::uint8_t>& frame) {
    if (!cardmesh::mesh::deviceRoleRelays(settings_.deviceRole)) {
        return;  // plain Client: never relays, only ever sends its own traffic
    }

    PacketHeader header;
    if (!cardmesh::mesh::peekHeader(frame.data(), frame.size(), header)) {
        return;
    }
    if (header.from == settings_.loraNodeNum) {
        return;  // our own packet, heard echoing back via another relay
    }
    if (header.hopLimit() == 0) {
        return;  // already exhausted -- this node is the last hop, don't relay further
    }

    const auto dedupKey = std::make_pair(header.from, header.id);
    if (std::find(recentlyRelayed_.begin(), recentlyRelayed_.end(), dedupKey) != recentlyRelayed_.end()) {
        return;  // already relayed this exact packet -- avoid flood loops
    }
    recentlyRelayed_.push_back(dedupKey);
    if (recentlyRelayed_.size() > kRelayHistorySize) {
        recentlyRelayed_.pop_front();
    }

    std::vector<std::uint8_t> relayFrame = frame;
    cardmesh::mesh::prepareRelayFrame(relayFrame, settings_.loraNodeNum);

    // Real Meshtastic waits out a short randomized contention window before
    // relaying, so two nodes that both heard the original don't transmit
    // their relay at the same instant -- this is a simplified fixed-range
    // approximation of that (real firmware scales it from SNR), not a full
    // CSMA implementation.
    std::this_thread::sleep_for(std::chrono::milliseconds(20 + (randomU32() % 180)));

    radio_.send(relayFrame.data(), relayFrame.size());
    radio_.startReceive();
}

void MeshtasticWorker::publishNodesSnapshot() {
    std::vector<LoraNodeEntry> current;
    current.reserve(heardNodes_.size());
    for (const auto& [nodeId, entry] : heardNodes_) {
        current.push_back(entry);
    }
    std::sort(current.begin(), current.end(),
              [](const LoraNodeEntry& a, const LoraNodeEntry& b) { return a.lastHeardAt > b.lastHeardAt; });

    std::lock_guard<std::mutex> lock(messages_.mutex);
    messages_.nodes = std::move(current);
}

void MeshtasticWorker::handleDecodedPacket(const DecodedPacket& decoded, float rssi, float snr) {
    // Every decoded packet, regardless of portnum, proves this node is
    // reachable right now -- tracked here rather than only in the Position
    // branch below so a node that only ever sends text still shows up in
    // the Nodes view.
    {
        LoraNodeEntry& node = heardNodes_[decoded.header.from];
        node.nodeId = decoded.header.from;
        node.lastHeardAt = static_cast<std::int64_t>(std::time(nullptr));
        node.rssi = rssi;
        node.snr = snr;
    }

    if (decoded.data.portnum == kTextMessageApp) {
        LoraMessageEntry entry;
        entry.channelName = decoded.channelName;
        entry.fromNode = decoded.header.from;
        entry.toNode = decoded.header.to;
        entry.text.assign(decoded.data.payload.begin(), decoded.data.payload.end());
        entry.timestamp = static_cast<std::int64_t>(std::time(nullptr));
        entry.outgoing = false;
        entry.rssi = rssi;
        entry.snr = snr;

        std::lock_guard<std::mutex> lock(messages_.mutex);
        messages_.messages.push_back(std::move(entry));
    } else if (decoded.data.portnum == kPositionApp) {
        cardmesh::mesh::pb::PositionMessage position;
        if (cardmesh::mesh::pb::decodePosition(decoded.data.payload.data(), decoded.data.payload.size(), position) &&
            position.hasLatLon) {
            char idBuf[16];
            std::snprintf(idBuf, sizeof(idBuf), "!%08x", decoded.header.from);

            MapNodeEntry entry;
            entry.id = idBuf;
            entry.name = idBuf;
            entry.latitude = position.latitude;
            entry.longitude = position.longitude;
            heardPositions_[decoded.header.from] = entry;
            heardNodes_[decoded.header.from].hasPosition = true;

            std::vector<MapNodeEntry> current;
            current.reserve(heardPositions_.size());
            for (const auto& [nodeNum, nodeEntry] : heardPositions_) {
                current.push_back(nodeEntry);
            }
            mapModel_.replaceSourceNodes(MapNodeSource::DirectLora, std::move(current));
        }
    } else if (decoded.data.portnum == kTelemetryApp) {
        cardmesh::mesh::pb::TelemetryMessage telemetry;
        if (cardmesh::mesh::pb::decodeTelemetry(decoded.data.payload.data(), decoded.data.payload.size(),
                                                telemetry)) {
            LoraNodeEntry& node = heardNodes_[decoded.header.from];
            if (telemetry.hasBatteryLevel) {
                node.batteryPercent = static_cast<int>(telemetry.batteryLevel);
            }
            if (telemetry.hasUptimeSeconds) {
                node.uptimeSeconds = static_cast<std::int64_t>(telemetry.uptimeSeconds);
            }
        }
    }

    publishNodesSnapshot();
}

}  // namespace cardmesh::ui
