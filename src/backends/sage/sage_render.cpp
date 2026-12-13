// SPDX-License-Identifier: MPL-2.0
#include "sage_render.hpp"
#include "render_abi_v1.hpp"
#include "sdk_header.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace lab {
namespace {
namespace abi = sage_v1::render;
void ok(int32_t r, const char *action) {
    if (r)
        throw std::runtime_error(std::string(action) + " failed (SAGE " + std::to_string(r) + ")");
}
class Renderer final : public SceneRenderer {
    SDL_SharedObject *library_ = nullptr;
    void *gpu_ = nullptr;
    void *renderer_ = nullptr;
    void *materials_ = nullptr;
    uint32_t box_ = 0, sphere_ = 0, material_ = 0;
    abi::Material preview_{};
    int width_ = 320, height_ = 200;
    sage_v1::DeviceConfig (*gpuDefault_)();
    void *(*gpuCreate_)(const sage_v1::DeviceConfig *);
    void (*gpuDestroy_)(void *);
    abi::Config (*configDefault_)();
    void *(*create_)(void *, const abi::Config *, const void *, const void *);
    void (*destroy_)(void *);
    int32_t (*resize_)(void *, int32_t, int32_t);
    int32_t (*boxCreate_)(void *, float, float, float, uint32_t *);
    int32_t (*sphereCreate_)(void *, float, uint32_t, uint32_t, uint32_t *);
    void (*begin_)(void *, const abi::Camera *, const void *, const void *);
    abi::Material (*materialDefault_)();
    abi::Material (*materialFromDesc_)(const void *);
    int32_t (*submit_)(void *, uint32_t, const sage_v1::scene::Transform *, const abi::Material *, int32_t);
    int32_t (*submitMat_)(void *, uint32_t, const sage_v1::scene::Transform *, uint32_t, int32_t);
    int32_t (*render_)(void *);
    int32_t (*read_)(void *, uint8_t *, int32_t);
    void (*bindMaterials_)(void *, const void *);
    void *(*libCreate_)(const abi::MaterialConfig *, const void *);
    void (*libDestroy_)(void *);
    int32_t (*upsert_)(void *, const void *, uint32_t *);
    uint64_t (*revision_)(const void *);
    void *(*vfsCreate_)(const char *, const void *);
    void (*vfsDestroy_)(void *);
    void *(*assetsCreate_)(const abi::AssetConfig *, const void *);
    void (*assetsDestroy_)(void *);
    int32_t (*mount_)(void *, const void *, const char *);
    int32_t (*load_)(void *, const char *, int32_t, uint64_t *);
    int32_t (*getMaterial_)(const void *, uint64_t, abi::MaterialView *);
    template <class T> void symbol(T &fn, const char *name) {
        auto p = SDL_LoadFunction(library_, name);
        if (!p)
            throw std::runtime_error(std::string("SDK lacks rendering symbol ") + name);
        fn = reinterpret_cast<T>(p);
    }
    void release() {
        if (renderer_)
            destroy_(renderer_);
        if (materials_)
            libDestroy_(materials_);
        if (gpu_)
            gpuDestroy_(gpu_);
        if (library_)
            SDL_UnloadObject(library_);
    }

  public:
    explicit Renderer(const Sdk &sdk) {
        auto verified = validateSdk(sdk.root);
        if (verified.id != sdk.id)
            throw std::runtime_error("SDK identity changed");
        for (const auto &d : abi::declarations)
            sdk_header::require(sdk.root / "include/sage" / d.header, d.begin, d.end, d.text, d.begin);
        library_ = SDL_LoadObject(sdk.engineLibrary.string().c_str());
        if (!library_)
            throw std::runtime_error(SDL_GetError());
        try {
            uint32_t (*version)();
            symbol(version, "sage_sdk_abi_version");
            if (version() != 1)
                throw std::runtime_error("Unsupported renderer ABI");
#define LOAD(member, name) symbol(member, name)
            LOAD(gpuDefault_, "sage_gpu_device_config_default");
            LOAD(gpuCreate_, "sage_gpu_device_create");
            LOAD(gpuDestroy_, "sage_gpu_device_destroy");
            LOAD(configDefault_, "sage_r3d_config_default");
            LOAD(create_, "sage_r3d_create");
            LOAD(destroy_, "sage_r3d_destroy");
            LOAD(resize_, "sage_r3d_resize");
            LOAD(boxCreate_, "sage_r3d_mesh_create_box");
            LOAD(sphereCreate_, "sage_r3d_mesh_create_sphere");
            LOAD(begin_, "sage_r3d_begin_scene");
            LOAD(materialDefault_, "sage_r3d_material_default");
            LOAD(materialFromDesc_, "sage_r3d_material_from_desc");
            LOAD(submit_, "sage_r3d_submit_mesh");
            LOAD(submitMat_, "sage_r3d_submit_mesh_mat");
            LOAD(render_, "sage_r3d_render");
            LOAD(read_, "sage_r3d_readback_rgba8");
            LOAD(bindMaterials_, "sage_r3d_set_material_lib");
            LOAD(libCreate_, "sage_material_lib_create");
            LOAD(libDestroy_, "sage_material_lib_destroy");
            LOAD(upsert_, "sage_material_lib_upsert");
            LOAD(revision_, "sage_material_lib_revision");
            LOAD(vfsCreate_, "sage_vfs_stdio_create");
            LOAD(vfsDestroy_, "sage_vfs_destroy");
            LOAD(assetsCreate_, "sage_asset_manager_create");
            LOAD(assetsDestroy_, "sage_asset_manager_destroy");
            LOAD(mount_, "sage_asset_mount_pack");
            LOAD(load_, "sage_asset_load");
            LOAD(getMaterial_, "sage_asset_get_material");
#undef LOAD
            auto gpu = gpuDefault_();
            gpu.backend = 1;
            gpu.presentMode = 0;
            gpu.width = width_;
            gpu.height = height_;
            gpu.budgetProfile = 1;
            gpu.memoryBudget = 0;
            gpu_ = gpuCreate_(&gpu);
            if (!gpu_)
                throw std::runtime_error("Cannot create SAGE Ink device");
            auto config = configDefault_();
            config.width = width_;
            config.height = height_;
            config.swapchain = 0;
            config.shadows = 0;
            config.hdr = 0;
            renderer_ = create_(gpu_, &config, nullptr, nullptr);
            if (!renderer_)
                throw std::runtime_error("Cannot create SAGE PBR renderer");
            preview_ = materialDefault_();
            abi::MaterialConfig lib{1024, 0};
            materials_ = libCreate_(&lib, nullptr);
            if (!materials_)
                throw std::runtime_error("Cannot create material library");
            bindMaterials_(renderer_, materials_);
            ok(boxCreate_(renderer_, 1, 1, 1, &box_), "Create box");
            ok(sphereCreate_(renderer_, 1, 12, 16, &sphere_), "Create sphere");
        } catch (...) {
            release();
            throw;
        }
    }
    ~Renderer() override { release(); }
    ScenePixels render(const SceneWorld &world, const RenderCamera &camera, uint32_t width,
                       uint32_t height) override {
        if (!width || !height || width > 1024 || height > 1024)
            throw std::runtime_error("Scene render dimensions must be 1–1024");
        if (width != uint32_t(width_) || height != uint32_t(height_)) {
            ok(resize_(renderer_, width, height), "Resize scene");
            width_ = int(width);
            height_ = int(height);
        }
        abi::Camera c{};
        std::copy(camera.eye.begin(), camera.eye.end(), c.position);
        std::copy(camera.target.begin(), camera.target.end(), c.target);
        std::copy(camera.up.begin(), camera.up.end(), c.up);
        c.fov = camera.fovDegrees;
        c.nearPlane = camera.nearPlane;
        c.farPlane = camera.farPlane;
        begin_(renderer_, &c, nullptr, nullptr);
        auto clay = materialDefault_();
        for (auto g : world.entities()) {
            auto state = world.capture(g);
            if (!state.physics && !state.render)
                continue;
            auto transform = world.worldTransform(g);
            auto mesh = box_;
            if (state.physics) {
                auto &body = *state.physics;
                if (body.shape == ColliderShape::Sphere) {
                    mesh = sphere_;
                    transform.scale = {body.dimensions[0], body.dimensions[0], body.dimensions[0]};
                } else
                    transform.scale = body.dimensions * 2.f;
            }
            sage_v1::scene::Transform t{};
            std::copy(transform.position.begin(), transform.position.end(), t.position);
            std::copy(transform.rotation.begin(), transform.rotation.end(), t.rotation);
            std::copy(transform.scale.begin(), transform.scale.end(), t.scale);
            if (material_)
                ok(submitMat_(renderer_, mesh, &t, material_, 0), "Submit material mesh");
            else
                ok(submit_(renderer_, mesh, &t, &clay, 0), "Submit mesh");
        }
        ok(render_(renderer_), "Render SAGE scene");
        ScenePixels result{width, height, std::vector<uint8_t>(size_t(width) * height * 4)};
        ok(read_(renderer_, result.rgba.data(), int(width * 4)), "Read scene");
        return result;
    }
    void material(const fs::path &path, const std::string &virtualPath) override {
        if (!fs::is_regular_file(path) || fs::is_symlink(path))
            throw std::runtime_error("Choose a regular project pack");
        void *vfs = vfsCreate_(path.parent_path().string().c_str(), nullptr);
        if (!vfs)
            throw std::runtime_error("Cannot open material VFS");
        abi::AssetConfig config{64, nullptr, 0};
        void *assets = assetsCreate_(&config, nullptr);
        try {
            if (!assets)
                throw std::runtime_error("Cannot create material asset manager");
            ok(mount_(assets, vfs, path.filename().string().c_str()), "Mount material pack");
            uint64_t handle = 0;
            ok(load_(assets, virtualPath.c_str(), 11, &handle), "Load material");
            abi::MaterialView view{};
            ok(getMaterial_(assets, handle, &view), "Read material library");
            if (!view.count || !view.descriptors)
                throw std::runtime_error("Material library is empty");
            // The first named material in the selected source drives this preview.
            uint32_t stable = 0;
            ok(upsert_(materials_, view.descriptors, &stable), "Publish material");
            material_ = stable;
            preview_ = materialFromDesc_(view.descriptors);
        } catch (...) {
            if (assets)
                assetsDestroy_(assets);
            vfsDestroy_(vfs);
            throw;
        }
        assetsDestroy_(assets);
        vfsDestroy_(vfs);
    }
    SceneMaterial previewMaterial() const override {
        SceneMaterial result;
        std::copy(preview_.color, preview_.color + 4, result.color.begin());
        result.metallic = preview_.metallic;
        result.roughness = preview_.roughness;
        result.emissive = preview_.emissive;
        result.ao = preview_.ao;
        return result;
    }
    uint32_t materialHandle() const override { return material_; }
    uint64_t materialRevision() const override { return revision_(materials_); }
};
} // namespace
std::unique_ptr<SceneRenderer> loadSageRenderer(const Sdk &sdk) { return std::make_unique<Renderer>(sdk); }
} // namespace lab
