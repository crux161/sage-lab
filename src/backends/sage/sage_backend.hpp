// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/backend.hpp"
#include "engine/registry.hpp"
#include <memory>

namespace lab {
std::unique_ptr<EngineBackend> loadSage(const Sdk& sdk);
}
