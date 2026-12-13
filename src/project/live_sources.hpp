// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "project.hpp"
#include <map>
#include <stdexcept>
namespace lab {
struct LiveChange {
    std::string asset, kind, error;
};
// Content polling catches same-size edits even when a tool preserves mtime.
// Each failed version reports once; fixing it reports another change.
class LiveSources {
    std::map<std::string, std::string> versions_;

  public:
    void reset() { versions_.clear(); }
    std::vector<LiveChange> poll(const Project &project) {
        std::map<std::string, std::string> next;
        std::vector<LiveChange> changes;
        for (const auto &asset : project.assets)
            if (asset.kind == "script" || asset.kind == "material") {
                std::string version, error;
                try {
                    auto path = project.sourcePath(asset);
                    if (std::filesystem::file_size(path) > 1024 * 1024)
                        throw std::runtime_error("Live source exceeds 1 MiB");
                    version = sha256(path);
                } catch (const std::exception &e) {
                    error = e.what();
                    version = "error:" + error;
                }
                auto previous = versions_.find(asset.id);
                if (previous != versions_.end() && previous->second != version)
                    changes.push_back({asset.id, asset.kind, error});
                next[asset.id] = std::move(version);
            }
        versions_ = std::move(next);
        return changes;
    }
};
} // namespace lab
