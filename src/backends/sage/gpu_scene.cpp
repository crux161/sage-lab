// SPDX-License-Identifier: MPL-2.0
#include "gpu_scene.hpp"
#include "gpu_scene_abi.hpp"
#include "sdk_header.hpp"
#include <SDL3/SDL.h>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <stdexcept>
namespace lab {
namespace {
using namespace sage_v1;
namespace abi = sage_v1::gpu_scene;
void ok(int32_t r, const char *action) {
    if (r)
        throw std::runtime_error(std::string(action) + " failed (SAGE " + std::to_string(r) + ")");
}
struct Vertex {
    math::Vec3 position, normal;
};
struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
};
MeshData box() {
    MeshData m;
    for (int axis = 0; axis < 3; ++axis)
        for (int sign : {-1, 1}) {
            math::Vec3 n{}, u{};
            n[axis] = float(sign);
            u[(axis + 1) % 3] = 1;
            auto v = math::cross(n, u);
            uint32_t first = uint32_t(m.vertices.size());
            for (auto xy : std::array<std::array<float, 2>, 4>{{{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}})
                m.vertices.push_back({n * .5f + u * (xy[0] * .5f) + v * (xy[1] * .5f), n});
            for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u})
                m.indices.push_back(first + i);
        }
    return m;
}
MeshData sphere(float radius = 1, float halfHeight = 0) {
    MeshData m;
    constexpr uint32_t hemisphereRows = 20, cols = 32;
    const uint32_t rows = hemisphereRows + (halfHeight > 0 ? 1u : 0u);
    for (uint32_t y = 0; y <= rows; ++y)
        for (uint32_t x = 0; x <= cols; ++x) {
            const uint32_t latitude = halfHeight > 0 && y > hemisphereRows / 2 ? y - 1 : y;
            float p = math::pi * float(latitude) / hemisphereRows, t = 2 * math::pi * float(x) / cols;
            math::Vec3 n{std::sin(p) * std::cos(t), std::cos(p), std::sin(p) * std::sin(t)};
            auto position = n * radius;
            position[1] += y <= hemisphereRows / 2 ? halfHeight : -halfHeight;
            m.vertices.push_back({position, n});
        }
    for (uint32_t y = 0; y < rows; ++y)
        for (uint32_t x = 0; x < cols; ++x) {
            uint32_t a = y * (cols + 1) + x, b = a + cols + 1;
            for (auto i : {a, a + 1, b, b, a + 1, b + 1})
                m.indices.push_back(i);
        }
    return m;
}
std::vector<uint32_t> shader(const char *name) {
    fs::path base(SDL_GetBasePath());
    for (auto root : {base / "shaders", base / "../shaders", base / "../Resources/shaders",
                      base / "../share/sage-lab/shaders"}) {
        auto path = root / name;
        if (!fs::is_regular_file(path))
            continue;
        auto size = fs::file_size(path);
        if (size % 4 || size > 1024 * 1024)
            throw std::runtime_error("Invalid editor shader");
        std::vector<uint32_t> data(size / 4);
        std::ifstream in(path, std::ios::binary);
        in.read(reinterpret_cast<char *>(data.data()), std::streamsize(size));
        if (!in || data.empty() || data[0] != 0x07230203)
            throw std::runtime_error("Cannot read editor SPIR-V");
        return data;
    }
    throw std::runtime_error("Editor scene shaders are missing; build with glslc installed");
}
class Scene final : public GpuScene {
    SDL_SharedObject *library_ = nullptr;
    void *gpu_;
    Handle pass_ = 0, pipeline_ = 0, vs_ = 0, fs_ = 0, camera_ = 0;
    struct Mesh {
        Handle vertex = 0, index = 0;
        uint32_t count = 0;
    };
    Mesh box_, sphere_;
    std::map<std::pair<float, float>, Mesh> capsules_;
    struct Target {
        Handle color = 0, depth = 0;
        uint32_t width = 0, height = 0;
    };
    std::array<Target, 2> targets_{};
    Result (*idle_)(void *) = nullptr;
    Result (*bufferCreate_)(void *, const abi::BufferDesc *, Handle *);
    void (*bufferDestroy_)(void *, Handle);
    Result (*upload_)(void *, Handle, uint64_t, const void *, uint64_t);
    Result (*shaderCreate_)(void *, const abi::ShaderDesc *, Handle *);
    void (*shaderDestroy_)(void *, Handle);
    Result (*pipelineCreate_)(void *, const abi::Pipeline *, Handle *);
    void (*pipelineDestroy_)(void *, Handle);
    Result (*passCreate_)(void *, const RenderPassDesc *, Handle *);
    void (*passDestroy_)(void *, Handle);
    Result (*textureCreate_)(void *, const TextureDesc *, Handle *);
    void (*textureDestroy_)(void *, Handle);
    Result (*begin_)(void *, const PassBegin *);
    Result (*end_)(void *);
    Result (*sample_)(void *, Handle);
    Result (*interop_)(const void *, Handle, VkTexture *);
    Result (*read_)(void *, Handle, uint8_t *, int32_t);
    Result (*bindPipeline_)(void *, Handle);
    Result (*push_)(void *, const void *, uint32_t);
    Result (*bindVertex_)(void *, Handle, uint64_t);
    Result (*bindIndex_)(void *, Handle, uint64_t, int32_t);
    Result (*bindUniform_)(void *, uint32_t, Handle);
    Result (*draw_)(void *, uint32_t, uint32_t, uint32_t, int32_t, uint32_t);
    template <class T> void load(T &fn, const char *name) {
        auto p = SDL_LoadFunction(library_, name);
        if (!p)
            throw std::runtime_error(std::string("SDK missing GPU scene symbol: ") + name);
        fn = reinterpret_cast<T>(p);
    }
    Mesh mesh(const MeshData &m) {
        Mesh out;
        try {
            abi::BufferDesc v{m.vertices.size() * sizeof(Vertex), 1, 0, m.vertices.data()};
            ok(bufferCreate_(gpu_, &v, &out.vertex), "Upload scene vertices");
            abi::BufferDesc i{m.indices.size() * 4, 2, 0, m.indices.data()};
            ok(bufferCreate_(gpu_, &i, &out.index), "Upload scene indices");
            out.count = uint32_t(m.indices.size());
        } catch (...) {
            if (out.vertex)
                bufferDestroy_(gpu_, out.vertex);
            throw;
        }
        return out;
    }
    void destroy(Mesh &m) {
        if (m.index)
            bufferDestroy_(gpu_, m.index);
        if (m.vertex)
            bufferDestroy_(gpu_, m.vertex);
        m = {};
    }
    void release() {
        if (!library_)
            return;
        if (gpu_ && idle_)
            idle_(gpu_);
        for (auto &t : targets_) {
            if (t.color)
                textureDestroy_(gpu_, t.color);
            if (t.depth)
                textureDestroy_(gpu_, t.depth);
        }
        destroy(box_);
        destroy(sphere_);
        for (auto &p : capsules_)
            destroy(p.second);
        if (camera_)
            bufferDestroy_(gpu_, camera_);
        if (pipeline_)
            pipelineDestroy_(gpu_, pipeline_);
        if (vs_)
            shaderDestroy_(gpu_, vs_);
        if (fs_)
            shaderDestroy_(gpu_, fs_);
        if (pass_)
            passDestroy_(gpu_, pass_);
        SDL_UnloadObject(library_);
    }

  public:
    Scene(const Sdk &sdk, void *gpu) : gpu_(gpu) {
        for (auto &d : abi::declarations)
            sdk_header::require(sdk.root / "include/sage" / d.header, d.begin, d.end, d.text, d.begin);
        library_ = SDL_LoadObject(sdk.engineLibrary.string().c_str());
        if (!library_)
            throw std::runtime_error(SDL_GetError());
        try {
#define LOAD(member, name) load(member, name)
            LOAD(idle_, "sage_gpu_device_wait_idle");
            LOAD(bufferCreate_, "sage_gpu_buffer_create");
            LOAD(bufferDestroy_, "sage_gpu_buffer_destroy");
            LOAD(upload_, "sage_gpu_buffer_upload");
            LOAD(shaderCreate_, "sage_gpu_shader_create");
            LOAD(shaderDestroy_, "sage_gpu_shader_destroy");
            LOAD(pipelineCreate_, "sage_gpu_graphics_pipeline_create");
            LOAD(pipelineDestroy_, "sage_gpu_pipeline_destroy");
            LOAD(passCreate_, "sage_gpu_render_pass_create");
            LOAD(passDestroy_, "sage_gpu_render_pass_destroy");
            LOAD(textureCreate_, "sage_gpu_texture_create");
            LOAD(textureDestroy_, "sage_gpu_texture_destroy");
            LOAD(begin_, "sage_gpu_cmd_begin_render_pass");
            LOAD(end_, "sage_gpu_cmd_end_render_pass");
            LOAD(sample_, "sage_gpu_texture_transition_for_sampling");
            LOAD(interop_, "sage_gpu_vk_get_texture_interop");
            LOAD(read_, "sage_gpu_texture_readback_rgba8");
            LOAD(bindPipeline_, "sage_gpu_cmd_bind_pipeline");
            LOAD(push_, "sage_gpu_cmd_push_constants");
            LOAD(bindVertex_, "sage_gpu_cmd_bind_vertex_buffer");
            LOAD(bindIndex_, "sage_gpu_cmd_bind_index_buffer");
            LOAD(bindUniform_, "sage_gpu_cmd_bind_uniform_buffer");
            LOAD(draw_, "sage_gpu_cmd_draw_indexed");
#undef LOAD
            RenderPassDesc pass{};
            pass.colorCount = 1;
            pass.colors[0] = {1, 1, 0, 0, 0};
            pass.hasDepth = 1;
            pass.depth = {5, 1, 1, 0, 0};
            ok(passCreate_(gpu_, &pass, &pass_), "Create lit scene pass");
            auto vertex = shader("scene.vert.spv"), fragment = shader("scene.frag.spv");
            abi::ShaderDesc sh{};
            sh.stage = 1;
            sh.spirv = vertex.data();
            sh.words = vertex.size();
            ok(shaderCreate_(gpu_, &sh, &vs_), "Create scene vertex shader");
            sh.stage = 2;
            sh.spirv = fragment.data();
            sh.words = fragment.size();
            ok(shaderCreate_(gpu_, &sh, &fs_), "Create scene fragment shader");
            abi::Pipeline pipeline{};
            pipeline.vertex = vs_;
            pipeline.fragment = fs_;
            pipeline.pass = pass_;
            pipeline.depthTest = 1;
            pipeline.depthWrite = 1;
            pipeline.depthCompare = 1;
            pipeline.pushBytes = 80;
            pipeline.stride = sizeof(Vertex);
            pipeline.attributeCount = 2;
            pipeline.attributes[0] = {0, 0, 3};
            pipeline.attributes[1] = {1, 12, 3};
            pipeline.uniforms = 1;
            ok(pipelineCreate_(gpu_, &pipeline, &pipeline_), "Create lit scene pipeline");
            abi::BufferDesc uniform{80, 4, 1, nullptr};
            ok(bufferCreate_(gpu_, &uniform, &camera_), "Create scene camera buffer");
            box_ = mesh(box());
            sphere_ = mesh(sphere());
        } catch (...) {
            release();
            throw;
        }
    }
    ~Scene() override { release(); }
    ViewportImage draw(unsigned index, uint32_t width, uint32_t height, const SceneWorld &world,
                       const RenderCamera &c, const SceneMaterial &material) override {
        for (float v : c.eye)
            if (!std::isfinite(v))
                throw std::runtime_error("Camera must be finite");
        for (float v : c.target)
            if (!std::isfinite(v))
                throw std::runtime_error("Camera must be finite");
        if (math::length(c.target - c.eye) < 1e-6f || !std::isfinite(c.fovDegrees) || c.fovDegrees <= 1 ||
            c.fovDegrees >= 179 || !std::isfinite(c.nearPlane) || !std::isfinite(c.farPlane) ||
            c.nearPlane <= 0 || c.farPlane <= c.nearPlane)
            throw std::runtime_error("Invalid scene camera");
        auto &target = targets_.at(index);
        width = std::clamp(width, 1u, 4096u);
        height = std::clamp(height, 1u, 4096u);
        // The camera UBO is host-visible and shared by submissions. Keep a
        // single in-flight authoring frame until a ring-buffer path is added.
        ok(idle_(gpu_), "Wait for scene resources");
        if (target.width != width || target.height != height) {
            if (target.color)
                textureDestroy_(gpu_, target.color);
            if (target.depth)
                textureDestroy_(gpu_, target.depth);
            target = {};
            TextureDesc color{width, height, 1, 1, 1 | 2 | 16};
            ok(textureCreate_(gpu_, &color, &target.color), "Create scene color");
            TextureDesc depth{width, height, 1, 5, 4};
            ok(textureCreate_(gpu_, &depth, &target.depth), "Create scene depth");
            target.width = width;
            target.height = height;
        }
        auto f = math::normalize(c.target - c.eye), r = math::normalize(math::cross(f, c.up)),
             u = math::cross(r, f);
        float view[16] = {r[0],
                          u[0],
                          -f[0],
                          0,
                          r[1],
                          u[1],
                          -f[1],
                          0,
                          r[2],
                          u[2],
                          -f[2],
                          0,
                          -math::dot(r, c.eye),
                          -math::dot(u, c.eye),
                          math::dot(f, c.eye),
                          1};
        float lens = 1 / std::tan(c.fovDegrees * math::pi / 360);
        float projection[16] = {};
        projection[0] = lens * float(height) / float(width);
        projection[5] = -lens;
        projection[10] = c.farPlane / (c.nearPlane - c.farPlane);
        projection[11] = -1;
        projection[14] = c.nearPlane * c.farPlane / (c.nearPlane - c.farPlane);
        float uniforms[20]{};
        for (int col = 0; col < 4; ++col)
            for (int row = 0; row < 4; ++row)
                for (int k = 0; k < 4; ++k)
                    uniforms[col * 4 + row] += projection[k * 4 + row] * view[col * 4 + k];
        std::copy(c.eye.begin(), c.eye.end(), uniforms + 16);
        uniforms[19] = 1;
        ok(upload_(gpu_, camera_, 0, uniforms, sizeof(uniforms)), "Upload scene camera");
        for (auto g : world.entities())
            if (auto b = world.physics(g))
                if (b->shape == ColliderShape::Capsule) {
                    auto key = std::make_pair(b->dimensions[0], b->dimensions[1]);
                    if (!capsules_.count(key)) {
                        if (capsules_.size() >= 128)
                            throw std::runtime_error("Capsule preview resource limit reached");
                        capsules_.emplace(key, mesh(sphere(key.first, key.second)));
                    }
                }
        PassBegin pass{};
        pass.pass = pass_;
        pass.colorCount = 1;
        pass.colors[0] = target.color;
        pass.depth = target.depth;
        pass.width = int(width);
        pass.height = int(height);
        pass.clears[0] = {{.055f, .07f, .075f, 1}, 0, 0};
        pass.depthClear.depth = 1;
        ok(begin_(gpu_, &pass), "Begin lit scene");
        try {
            ok(bindPipeline_(gpu_, pipeline_), "Bind scene pipeline");
            ok(bindUniform_(gpu_, 0, camera_), "Bind scene camera");
            for (auto g : world.entities()) {
                auto state = world.capture(g);
                if (!state.physics && !state.render)
                    continue;
                auto transform = world.worldTransform(g);
                const Mesh *geometry = &box_;
                if (state.physics) {
                    auto &b = *state.physics;
                    if (b.shape == ColliderShape::Sphere) {
                        geometry = &sphere_;
                        transform.scale = {b.dimensions[0], b.dimensions[0], b.dimensions[0]};
                    } else if (b.shape == ColliderShape::Capsule) {
                        auto key = std::make_pair(b.dimensions[0], b.dimensions[1]);
                        auto found = capsules_.find(key);
                        geometry = &found->second;
                        transform.scale = {1, 1, 1};
                    } else
                        transform.scale = b.dimensions * 2.f;
                }
                bool degenerate = false;
                for (float v : transform.scale)
                    if (!std::isfinite(v) || std::abs(v) < 1e-6f)
                        degenerate = true;
                if (degenerate)
                    continue;
                float object[20]{};
                std::copy(transform.position.begin(), transform.position.end(), object);
                std::copy(transform.rotation.begin(), transform.rotation.end(), object + 4);
                std::copy(transform.scale.begin(), transform.scale.end(), object + 8);
                std::copy(material.color.begin(), material.color.end(), object + 12);
                object[16] = material.metallic;
                object[17] = material.roughness;
                object[18] = material.emissive;
                object[19] = material.ao;
                ok(push_(gpu_, object, sizeof(object)), "Bind scene object");
                ok(bindVertex_(gpu_, geometry->vertex, 0), "Bind scene vertices");
                ok(bindIndex_(gpu_, geometry->index, 0, 1), "Bind scene indices");
                ok(draw_(gpu_, geometry->count, 1, 0, 0, 0), "Draw scene mesh");
            }
        } catch (...) {
            end_(gpu_);
            throw;
        }
        ok(end_(gpu_), "End lit scene");
        ok(sample_(gpu_, target.color), "Sample lit scene");
        VkTexture image{};
        ok(interop_(gpu_, target.color, &image), "Query lit scene image");
        return {image.imageView, image.layout, image.width, image.height};
    }
    std::vector<uint8_t> read(unsigned index) override {
        auto &t = targets_.at(index);
        ok(idle_(gpu_), "Wait for scene readback");
        std::vector<uint8_t> data(size_t(t.width) * t.height * 4);
        ok(read_(gpu_, t.color, data.data(), int(t.width * 4)), "Read lit scene");
        return data;
    }
};
} // namespace
std::unique_ptr<GpuScene> loadSageGpuScene(const Sdk &sdk, void *device) {
    return std::make_unique<Scene>(sdk, device);
}
} // namespace lab
