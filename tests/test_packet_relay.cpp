#include <cstdint>
#include <vector>

#include "TestRunner.h"
#include "mesh/MeshCorePacketCodec.h"
#include "mesh/MeshPacketCodec.h"

using namespace cardmesh::mesh;

CARDMESH_TEST_MAIN_BEGIN()

    // --- Meshtastic: peekHeader + prepareRelayFrame ---
    {
        KnownChannel channel;
        channel.name = "LongFast";
        channel.key.assign(16, 0x42);

        const std::string text = "hello mesh";
        auto frame = encodePacket(/*from=*/0x11223344, PacketHeader::kBroadcast, /*id=*/0xAABBCCDD, channel,
                                   /*portnum=*/1, reinterpret_cast<const std::uint8_t*>(text.data()), text.size(),
                                   /*hopLimit=*/3);

        PacketHeader peeked;
        CARDMESH_CHECK(peekHeader(frame.data(), frame.size(), peeked));
        CARDMESH_CHECK(peeked.from == 0x11223344);
        CARDMESH_CHECK(peeked.hopLimit() == 3);
        CARDMESH_CHECK(peeked.relayNode == 0);

        // Too short to contain a header at all.
        PacketHeader tooShort;
        CARDMESH_CHECK(!peekHeader(frame.data(), 10, tooShort));

        prepareRelayFrame(frame, /*relayingNodeNum=*/0x000000AB);
        PacketHeader afterRelay;
        CARDMESH_CHECK(peekHeader(frame.data(), frame.size(), afterRelay));
        CARDMESH_CHECK(afterRelay.hopLimit() == 2);  // decremented
        CARDMESH_CHECK(afterRelay.relayNode == 0xAB);  // stamped with relayer's last byte
        CARDMESH_CHECK(afterRelay.from == 0x11223344);  // original sender untouched
        CARDMESH_CHECK(afterRelay.id == 0xAABBCCDD);  // same packet identity -- dedup still matches it

        // Relaying again (as if we were a second hop) decrements once more.
        prepareRelayFrame(frame, /*relayingNodeNum=*/0x000000CD);
        PacketHeader afterSecondRelay;
        CARDMESH_CHECK(peekHeader(frame.data(), frame.size(), afterSecondRelay));
        CARDMESH_CHECK(afterSecondRelay.hopLimit() == 1);
        CARDMESH_CHECK(afterSecondRelay.relayNode == 0xCD);
    }

    // --- MeshCore: prepareMeshCoreRelayFrame ---
    {
        const std::vector<std::uint8_t> payload = {0x01, 0x02, 0x03, 0x04};
        auto frame = encodeMeshCoreFloodPacket(kMeshCorePayloadTypeAdvert, payload);

        MeshCoreRawPacket decoded;
        CARDMESH_CHECK(decodeMeshCoreRawPacket(frame.data(), frame.size(), decoded));
        CARDMESH_CHECK(decoded.path.empty());
        CARDMESH_CHECK(decoded.pathHashSize == 1);
        CARDMESH_CHECK(decoded.payload == payload);

        const std::uint8_t relayerHash[4] = {0xAA, 0xBB, 0xCC, 0xDD};
        auto relayed = prepareMeshCoreRelayFrame(decoded, relayerHash, sizeof(relayerHash));
        CARDMESH_CHECK(!relayed.empty());

        MeshCoreRawPacket afterRelay;
        CARDMESH_CHECK(decodeMeshCoreRawPacket(relayed.data(), relayed.size(), afterRelay));
        CARDMESH_CHECK(afterRelay.path.size() == 1);
        CARDMESH_CHECK(afterRelay.path[0] == 0xAA);  // only the first pathHashSize (1) bytes used
        CARDMESH_CHECK(afterRelay.payload == payload);  // payload untouched by relay
        CARDMESH_CHECK(afterRelay.header == decoded.header);  // route/payload type preserved

        // Relay again, as a second hop -- path grows to two entries.
        auto relayedTwice = prepareMeshCoreRelayFrame(afterRelay, relayerHash, sizeof(relayerHash));
        CARDMESH_CHECK(!relayedTwice.empty());
        MeshCoreRawPacket afterSecondRelay;
        CARDMESH_CHECK(decodeMeshCoreRawPacket(relayedTwice.data(), relayedTwice.size(), afterSecondRelay));
        CARDMESH_CHECK(afterSecondRelay.path.size() == 2);

        // A path already at the 63-hop cap refuses to grow further.
        MeshCoreRawPacket fullPath = decoded;
        fullPath.path.assign(63, 0x01);
        CARDMESH_CHECK(prepareMeshCoreRelayFrame(fullPath, relayerHash, sizeof(relayerHash)).empty());
    }

CARDMESH_TEST_MAIN_END()
