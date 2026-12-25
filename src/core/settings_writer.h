#pragma once

// Changes one setting in the text of settings.yaml without rewriting the file: the user's
// comments, order, blank lines, quoting and line endings stay as they were. Used by the settings
// page of the launcher.

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/settings.h"

namespace kamil {

// `value` as a YAML scalar for a setting of `kind`: plain when that reads back the same, else in
// single quotes ("#0078D4", "a: b", "yes", "007"). Lists and objects are not scalars: empty result.
std::string yaml_scalar(Kind kind, const Value& value);

// Sets "section.key" to `scalar` (already formatted, see yaml_scalar), or removes the key when
// `scalar` is nullopt (the setting goes back to its default). A missing key is added at the end of
// its section, a missing section at the end of the file. Returns nullopt when the file is laid out
// in a way this line editor does not handle (a flow mapping such as "general: {language: tr}"):
// the caller then sends the user to the file.
std::optional<std::string> set_yaml_scalar(std::string_view yaml, std::string_view key, const std::optional<std::string>& scalar);

// Sets the list "section.key" to `items` as a block list ("- item" lines, quoted where needed;
// "[]" when empty). The key line and its trailing comment stay; lines of the old list, including
// comments between its items, are replaced. Same failure as set_yaml_scalar.
std::optional<std::string> set_yaml_list(std::string_view yaml, std::string_view key, const std::vector<std::string>& items);

// Adds an object ("- { name: Office, host: '192.168.1.50' }") at the end of the list "section.key"; what is
// there stays as it is, comments included. nullopt also for a list written on one line ("[{…}, {…}]").
std::optional<std::string> add_yaml_object(std::string_view yaml, std::string_view key,
                                           const std::vector<std::pair<std::string, std::string>>& fields);

}  // namespace kamil
