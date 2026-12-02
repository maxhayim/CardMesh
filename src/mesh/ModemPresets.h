#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace cardmesh::mesh {

// Meshtastic's LoRa modem presets (meshtastic_Config_LoRaConfig_ModemPreset),
// in the same fast<->slow, short<->long order Meshtastic's own app lists
// them. Radio params (see modemPresetBandwidthKhz/SpreadingFactor/CodingRate
// below) are read verbatim, non-wideLora case, from meshtastic/firmware's
// src/mesh/MeshRadio.h::modemPresetToParams() -- CardMesh doesn't implement
// the wideLora bandwidth-doubling some regions use (e.g. 2.4GHz, see
// LoraRegion::Lora24Ghz): a pre-existing gap in CardMesh's frequency/
// bandwidth handling, not something introduced by adding preset selection.
enum class ModemPreset {
    ShortTurbo,
    ShortFast,
    ShortSlow,
    MediumFast,
    MediumSlow,
    LongFast,
    LongModerate,
    LongTurbo,
    LongSlow,
    Count,
};

constexpr std::size_t kModemPresetCount = static_cast<std::size_t>(ModemPreset::Count);

// Short display name for the Settings screen row, e.g. "Long Fast".
const char* modemPresetDisplayName(ModemPreset preset);

// Stable identifier for config.json persistence -- also the exact string
// real Meshtastic firmware uses as the Primary channel's default name for
// this preset (e.g. "LongFast", "MediumFast"). CardMesh's direct-LoRa
// channel naming and frequency-slot hash both reuse it as-is, see
// MeshtasticWorker::makePrimaryChannel() and
// mesh::loraRegionPrimaryFrequencyMhzForPreset() in LoraRegions.h.
const char* modemPresetConfigName(ModemPreset preset);

// Reverse of modemPresetConfigName; falls back to LongFast (real
// Meshtastic's own default) for an empty or unrecognized value.
ModemPreset modemPresetFromConfigName(const std::string& name);

ModemPreset nextModemPreset(ModemPreset preset);

float modemPresetBandwidthKhz(ModemPreset preset);
std::uint8_t modemPresetSpreadingFactor(ModemPreset preset);
std::uint8_t modemPresetCodingRate(ModemPreset preset);

}  // namespace cardmesh::mesh
