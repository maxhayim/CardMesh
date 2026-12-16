#pragma once

#include <optional>
#include <string>
#include <vector>

#include "storage/Settings.h"

namespace cardmesh::storage {

// Backs `cardmesh --set <key>=<value>`, `--get <key>`, and `--list`: a
// terminal/SSH alternative to hand-editing ~/.config/cardmesh/config.json
// or using the on-device Settings screen. Keys match the JSON field names
// Settings::save() writes (see Settings.cpp), not AppSettings' own member
// names, so `--list`'s output can be pasted straight into the config file.
// Deliberately a plain key/value interface, not a generic schema -- there
// are only 15 fields, not enough to justify reflection/validation
// machinery a more "general" settings API would need.

// Applies `value` to `settings`'s field named `key`, in place. Returns
// false (leaving `settings` unchanged, and `error` set) for an unknown key
// or a value that fails to parse for that key's type -- e.g. a
// non-integer "port" or a modem preset name that isn't one of the 9 real
// ones. Silently falling back to a default here, the way
// modemPresetFromConfigName does for a corrupt config file, would turn a
// CLI typo into a silent wrong setting instead of a clear error.
bool settingsCliSet(AppSettings& settings, const std::string& key, const std::string& value, std::string& error);

// Returns the current value of `key` in the same string form settingsCliSet
// accepts, or std::nullopt for an unknown key. One exception to the "plain
// key/value" rule: "meshCorePublicKey" is also accepted here (hex-encoded,
// derived on the fly from meshCoreIdentitySeedHex) even though it isn't a
// real AppSettings field or listed in settingsCliKeys() -- settingsCliSet
// rejects writing it directly, with an error pointing at the real field.
std::optional<std::string> settingsCliGet(const AppSettings& settings, const std::string& key);

// Every known key, in config-file order, for `--list`.
std::vector<std::string> settingsCliKeys();

}  // namespace cardmesh::storage
