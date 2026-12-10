// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/registry.hpp"
#include "engine/scene.hpp"
#include <memory>

namespace lab {
// Loads the SDK's engine library independently of any GPU device, verifies the
// S3 scene ABI against the SDK's own headers, and creates SAGEBIN1 worlds.
std::unique_ptr<SceneRuntime> loadSageScenes(const Sdk& sdk);
}
