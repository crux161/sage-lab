// SPDX-License-Identifier: MPL-2.0
#include "backends/sage/sage_backend.hpp"
#include "backends/sage/sage_scene.hpp"
#include "build/build.hpp"
#include "backends/sage/sage_render.hpp"
#include "project/live_sources.hpp"
#include "project/project.hpp"
#include "project/scene_document.hpp"
#include <SDL3/SDL.h>
#include <chrono>
#include <iostream>
#include <set>
#include <stdexcept>
using namespace lab;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x))                                                                                            \
            throw std::runtime_error("Failed line " + std::to_string(__LINE__) + ": " #x);                   \
    } while (0)
template <class F> void rejects(F f) {
    bool rejected = false;
    try {
        f();
    } catch (const std::exception &) {
        rejected = true;
    }
    CHECK(rejected);
}
int main(int argc, char **argv) {
    if (argc < 2)
        return 1;
    auto root =
        fs::temp_directory_path() /
        ("mochibu-live-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        fs::create_directories(root / "game");
        Registry registry(root / "registry");
        auto sdk = registry.importSdk(argv[1]);
        auto runtime = loadSageScenes(sdk);
        auto world = runtime->create();
        EntityState cube;
        cube.guid = randomGuid();
        cube.label = "Crate";
        cube.transform = Transform{};
        cube.physics = PhysicsBody{};
        cube.physics->mass = 2;
        cube.transform->position[1] = 2;
        world->restore(cube);
        auto renderer = loadSageRenderer(sdk);
        RenderCamera camera;
        auto start = std::chrono::steady_clock::now();
        auto clay = renderer->render(*world, camera, 256, 192);
        std::set<uint32_t> colors;
        for (size_t i = 0; i < clay.rgba.size(); i += 4) {
            uint32_t c = clay.rgba[i] | uint32_t(clay.rgba[i + 1]) << 8 | uint32_t(clay.rgba[i + 2]) << 16;
            colors.insert(c);
        }
        CHECK(colors.size() > 10);
        auto project = Project::create(root / "game/project.sagelab", "Live", sdk.id, "");
        writeText(root / "tint.mat.ini", "[Preview]\nbase_color = 0.9, 0.05, 0.02, 1\nroughness = 0.5\n");
        project.importAsset(root / "tint.mat.ini");
        LiveSources watcher;
        CHECK(watcher.poll(project).empty());
        auto originalTime = fs::last_write_time(project.sourcePath(project.assets[0]));
        writeText(project.sourcePath(project.assets[0]),
                  "[Preview]\nbase_color = 0.8, 0.05, 0.02, 1\nroughness = 0.5\n");
        fs::last_write_time(project.sourcePath(project.assets[0]), originalTime);
        CHECK(watcher.poll(project).size() == 1);
        CHECK(watcher.poll(project).empty());
        std::atomic<bool> cancel{false};
        auto build = buildProject(project, sdk, "", cancel);
        renderer->material(build.output, project.assets[0].virtualPath);
        auto handle = renderer->materialHandle();
        CHECK(handle != 0);
        auto revision = renderer->materialRevision();
        auto red = renderer->render(*world, camera, 256, 192);
        CHECK(red.rgba != clay.rgba);
        writeText(project.sourcePath(project.assets[0]),
                  "[Preview]\nbase_color = 0.02, 0.1, 0.9, 1\nroughness = 0.5\n");
        buildProject(project, sdk, "", cancel);
        renderer->material(build.output, project.assets[0].virtualPath);
        CHECK(renderer->materialHandle() == handle && renderer->materialRevision() > revision);
        auto blue = renderer->render(*world, camera, 256, 192);
        CHECK(blue.rgba != red.rgba);
        rejects([&] { renderer->material(build.output, "material/missing"); });
        CHECK(renderer->materialHandle() == handle &&
              renderer->render(*world, camera, 256, 192).rgba == blue.rgba);
        rejects([&] { renderer->render(*world, camera, 0, 192); });
        auto resized = renderer->render(*world, camera, 128, 96);
        CHECK(resized.rgba.size() == 128 * 96 * 4);
#ifdef SAGELAB_HAS_SCENE_SHADERS
        // Shared SAGE Vulkan device: true indexed triangles, depth, material changes,
        // a second independent viewport, and image resize/readback.
        auto gpu = loadSage(sdk);
        gpu->attachWindow(nullptr);
        CHECK(gpu->sceneSupport().empty());
        auto drawGpu = [&](uint32_t w, uint32_t h) {
            gpu->beginFrame();
            gpu->renderScene(0, w, h, *world, camera, renderer->previewMaterial());
            gpu->clearViewport(1, 32, 32, {.2f, .3f, .4f, 1});
            gpu->endFrame();
            return gpu->readViewport(0);
        };
        auto gpuBlue = drawGpu(256, 192);
        CHECK(gpuBlue.size() == 256 * 192 * 4);
        std::set<uint32_t> gpuColors;
        for (size_t i = 0; i < gpuBlue.size(); i += 4)
            gpuColors.insert(gpuBlue[i] | uint32_t(gpuBlue[i + 1]) << 8 | uint32_t(gpuBlue[i + 2]) << 16);
        auto gpuSurface = SDL_CreateSurfaceFrom(256, 192, SDL_PIXELFORMAT_RGBA32, gpuBlue.data(), 256 * 4);
        CHECK(gpuSurface && SDL_SaveBMP(gpuSurface, (root / "gpu-blue.bmp").string().c_str()));
        SDL_DestroySurface(gpuSurface);
        CHECK(gpuColors.size() > 3);
        auto sphereState = world->capture(cube.guid);
        sphereState.physics->shape = ColliderShape::Sphere;
        world->destroy(cube.guid);
        world->restore(sphereState);
        auto spherePixels = drawGpu(256, 192);
        CHECK(spherePixels != gpuBlue);
        sphereState.physics->shape = ColliderShape::Capsule;
        sphereState.physics->dimensions = {.5f, .8f, .5f};
        world->destroy(cube.guid);
        world->restore(sphereState);
        CHECK(drawGpu(256, 192) != spherePixels);
        world->destroy(cube.guid);
        world->restore(cube);
        writeText(project.sourcePath(project.assets[0]),
                  "[Preview]\nbase_color = 0.9, 0.05, 0.02, 1\nroughness = 0.5\n");
        buildProject(project, sdk, "", cancel);
        renderer->material(build.output, project.assets[0].virtualPath);
        auto gpuRed = drawGpu(256, 192);
        CHECK(gpuRed != gpuBlue);
        CHECK(renderer->materialHandle() == handle);
        auto hidden = cube;
        hidden.guid = {UINT64_MAX,UINT64_MAX}; // Draw the hidden object last: this needs depth testing.
        hidden.physics->dimensions = {.1f, .1f, .1f};
        hidden.transform->position = cube.transform->position + (cube.transform->position - camera.eye) * .5f;
        world->restore(hidden);
        CHECK(drawGpu(256, 192) == gpuRed);
        world->destroy(hidden.guid);
        CHECK(drawGpu(128, 96).size() == 128 * 96 * 4);
        gpu.reset();
#endif
        auto moved = *cube.transform;
        moved.position[0] = 2;
        world->setTransform(cube.guid, moved);
        CHECK(renderer->render(*world, camera, 128, 96).rgba != resized.rgba);
        auto noScript = project;
        writeText(root / "game.sage", "let count = 0; fn main() { while (1) { count = count + 1; yield; } }");
        project.importAsset(root / "game.sage");
        project.startupScript = project.assets.back().id;
        project.save();
        CHECK(Project::open(project.manifest).startupScript == project.startupScript);
        noScript.save();
        CHECK(Project::open(project.manifest).startupScript.empty());
        project.save();
        if (argc == 3) {
            fs::path fixture = argv[2];
            fs::create_directories(fixture);
            auto surface = SDL_CreateSurfaceFrom(int(blue.width), int(blue.height), SDL_PIXELFORMAT_RGBA32,
                                                 blue.rgba.data(), int(blue.width * 4));
            CHECK(surface && SDL_SaveBMP(surface, (fixture / "engine-blue.bmp").string().c_str()));
            SDL_DestroySurface(surface);
            auto review = Project::create(fixture / "project.sagelab", "E4 Live Playground", sdk.id, "");
            review.importAsset(project.sourcePath(project.assets[0]));
            review.importAsset(root / "game.sage");
            review.startupScript = review.assets.back().id;
            auto floor = cube;
            floor.guid = randomGuid();
            floor.label = "Ground";
            floor.transform->position = {0, -1, 0};
            floor.physics->dimensions = {4, .5f, 4};
            floor.physics->flags = PhysicsBody::Static;
            floor.physics->mass = 0;
            world->restore(floor);
            review.createScene("Main", world->serialize());
            review.save();
            buildProject(review, sdk, "", cancel);
            std::cout << "Fixture: " << fixture << "\nRegistry: " << registry.root() << '\n';
            // Keep the imported SDK for a GUI review.
            return 0;
        }
        auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        std::cout << "SAGE PBR pixels, material reload with stable handle, rollback, resize and script "
                     "project round trips passed ("
                  << ms << " ms)\n";
        fs::remove_all(root);
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\nFixture: " << root << '\n';
        return 1;
    }
}
