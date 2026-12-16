#include "DeviceRole.h"

namespace cardmesh::mesh {

namespace {

struct RoleSpec {
    DeviceRole role;
    const char* displayName;
    const char* configName;
    std::uint8_t meshtasticWireValue;
};

constexpr RoleSpec kRoles[kDeviceRoleCount] = {
    {DeviceRole::Client, "Client", "client", 0},
    {DeviceRole::Router, "Router", "router", 2},
    {DeviceRole::Repeater, "Repeater", "repeater", 4},
};

const RoleSpec& specFor(DeviceRole role) {
    const auto index = static_cast<std::size_t>(role);
    if (index >= kDeviceRoleCount) {
        return kRoles[static_cast<std::size_t>(DeviceRole::Client)];
    }
    return kRoles[index];
}

}  // namespace

bool deviceRoleRelays(DeviceRole role) { return role == DeviceRole::Router || role == DeviceRole::Repeater; }

const char* deviceRoleDisplayName(DeviceRole role) { return specFor(role).displayName; }

const char* deviceRoleConfigName(DeviceRole role) { return specFor(role).configName; }

DeviceRole deviceRoleFromConfigName(const std::string& name) {
    for (const RoleSpec& spec : kRoles) {
        if (name == spec.configName) {
            return spec.role;
        }
    }
    return DeviceRole::Client;
}

DeviceRole nextDeviceRole(DeviceRole role) {
    const auto index = static_cast<std::size_t>(role);
    const std::size_t next = (index + 1) % kDeviceRoleCount;
    return kRoles[next].role;
}

std::uint8_t deviceRoleMeshtasticWireValue(DeviceRole role) { return specFor(role).meshtasticWireValue; }

}  // namespace cardmesh::mesh
