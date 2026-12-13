// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/registry.hpp"
#include "engine/schema.hpp"
#include <memory>

namespace lab {
// Loads the SDK's engine and pack libraries, verifies the S4 schema reflection
// ABI against the SDK's own headers, and serves reflected schemas: project
// schema INIs compiled by the SDK itself, and the engine's component types.
std::unique_ptr<SchemaRuntime> loadSageSchemas(const Sdk& sdk);
}
