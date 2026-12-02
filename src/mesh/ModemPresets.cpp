#include "ModemPresets.h"

namespace cardmesh::mesh {

namespace {

struct PresetSpec {
    ModemPreset preset;
    const char* displayName;
    const char* configName;  // == Meshtastic's default Primary channel name for this preset
    float bandwidthKhz;
    std::uint8_t spreadingFactor;
    std::uint8_t codingRate;
};

// bandwidthKhz/spreadingFactor/codingRate columns: read verbatim (the
// non-wideLora case) from meshtastic/firmware's
// src/mesh/MeshRadio.h::modemPresetToParams(). MediumFast's row matches
// what CardMesh already hardcoded before this file existed, confirming the
// two sources agree.
constexpr PresetSpec kPresets[kModemPresetCount] = {
    {ModemPreset::ShortTurbo, "Short Turbo", "ShortTurbo", 500.0f, 7, 5},
    {ModemPreset::ShortFast, "Short Fast", "ShortFast", 250.0f, 7, 5},
    {ModemPreset::ShortSlow, "Short Slow", "ShortSlow", 250.0f, 8, 5},
    {ModemPreset::MediumFast, "Medium Fast", "MediumFast", 250.0f, 9, 5},
    {ModemPreset::MediumSlow, "Medium Slow", "MediumSlow", 250.0f, 10, 5},
    {ModemPreset::LongFast, "Long Fast", "LongFast", 250.0f, 11, 5},
    {ModemPreset::LongModerate, "Long Moderate", "LongModerate", 125.0f, 11, 8},
    {ModemPreset::LongTurbo, "Long Turbo", "LongTurbo", 500.0f, 11, 8},
    {ModemPreset::LongSlow, "Long Slow", "LongSlow", 125.0f, 12, 8},
};

const PresetSpec& specFor(ModemPreset preset) {
    const auto index = static_cast<std::size_t>(preset);
    if (index >= kModemPresetCount) {
        return kPresets[static_cast<std::size_t>(ModemPreset::LongFast)];
    }
    return kPresets[index];
}

}  // namespace

const char* modemPresetDisplayName(ModemPreset preset) { return specFor(preset).displayName; }

const char* modemPresetConfigName(ModemPreset preset) { return specFor(preset).configName; }

ModemPreset modemPresetFromConfigName(const std::string& name) {
    for (const PresetSpec& spec : kPresets) {
        if (name == spec.configName) {
            return spec.preset;
        }
    }
    return ModemPreset::LongFast;
}

ModemPreset nextModemPreset(ModemPreset preset) {
    const auto index = static_cast<std::size_t>(preset);
    const std::size_t next = (index + 1) % kModemPresetCount;
    return kPresets[next].preset;
}

float modemPresetBandwidthKhz(ModemPreset preset) { return specFor(preset).bandwidthKhz; }

std::uint8_t modemPresetSpreadingFactor(ModemPreset preset) { return specFor(preset).spreadingFactor; }

std::uint8_t modemPresetCodingRate(ModemPreset preset) { return specFor(preset).codingRate; }

}  // namespace cardmesh::mesh
