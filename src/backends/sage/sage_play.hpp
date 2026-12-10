// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/play.hpp"
#include "engine/registry.hpp"
#include <functional>
#include <memory>
#include <vector>

namespace lab::sage_v1::scene { struct World; }
// Backend-internal: sage_scene.cpp uses this to implement SceneRuntime::play.
namespace lab::sage_play {
class Api;
// Verifies the S5 play surface against the SDK's own headers and resolves it
// from the engine library. Throws a user-facing reason when the SDK lacks it.
std::shared_ptr<Api> load(const Sdk& sdk);
// Wraps a world the session owns in a SceneWorld view that never destroys it.
using ViewFactory = std::function<std::unique_ptr<SceneWorld>(sage_v1::scene::World*)>;
std::unique_ptr<PlaySession> start(std::shared_ptr<Api> api, ViewFactory views, const std::vector<uint8_t>& scene, const PlayOptions& options);
}
