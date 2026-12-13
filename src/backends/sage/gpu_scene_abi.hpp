// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "abi_v1.hpp"
#include "scene_abi_v1.hpp"
namespace lab::sage_v1::gpu_scene {
struct BufferDesc {
    uint64_t bytes;
    uint32_t usage;
    int32_t memory;
    const void *data;
};
struct ShaderDesc {
    int32_t stage;
    const char *entry;
    const uint32_t *spirv;
    size_t words;
    const char *glsl;
    const char *essl;
    void *fragment;
    void *compute;
    const void *user;
};
struct Attribute {
    uint32_t location, offset, components;
};
struct Pipeline {
    uint64_t vertex, fragment, pass;
    uint32_t subpass;
    int32_t topology, cull, depthTest, depthWrite, depthCompare, blend, colorDisable;
    uint32_t pushBytes, stride, attributeCount;
    Attribute attributes[8];
    uint32_t uniforms, textures, storage;
};
static_assert(sizeof(BufferDesc) == 24 && sizeof(ShaderDesc) == 72 && offsetof(ShaderDesc, spirv) == 16);
static_assert(sizeof(Pipeline) == 176 && offsetof(Pipeline, attributes) == 68);
inline constexpr scene::Declaration declarations[] = {
    {"sage_gpu.h", "typedef struct SageGpuBufferDesc {", "} SageGpuBufferDesc;",
     "typedefstructSageGpuBufferDesc{uint64_tsize_bytes;uint32_tusage;SageGpuMemoryUsagememory;constvoid*"
     "initial_data;}SageGpuBufferDesc;"},
    {"sage_gpu.h", "typedef struct SageGpuShaderDesc {", "} SageGpuShaderDesc;",
     "typedefstructSageGpuShaderDesc{SageGpuShaderStagestage;constchar*entry_point;constuint32_t*spirv_words;"
     "size_tspirv_word_count;constchar*glsl330_source;constchar*essl310_source;SageGpuInkFragmentFnink_"
     "fragment_fn;SageGpuInkComputeFnink_compute_fn;constvoid*ink_user_data;}SageGpuShaderDesc;"},
    {"sage_gpu.h", "typedef struct SageGpuVertexAttribute {", "} SageGpuVertexAttribute;",
     "typedefstructSageGpuVertexAttribute{uint32_tlocation;uint32_toffset_bytes;uint32_tcomponent_count;}"
     "SageGpuVertexAttribute;"},
    {"sage_gpu.h", "typedef struct SageGpuGraphicsPipelineDesc {", "} SageGpuGraphicsPipelineDesc;",
     "typedefstructSageGpuGraphicsPipelineDesc{SageGpuShadervertex_shader;SageGpuShaderfragment_shader;"
     "SageGpuRenderPassrender_pass;uint32_tsubpass_index;SageGpuTopologytopology;SageGpuCullModecull_mode;"
     "int32_tdepth_test;int32_tdepth_write;SageGpuCompareOpdepth_compare;int32_tblend_enable;int32_tcolor_"
     "write_disable;uint32_tpush_constant_size;uint32_tvertex_stride_bytes;uint32_tvertex_attribute_count;"
     "SageGpuVertexAttributevertex_attributes[SAGE_GPU_MAX_VERTEX_ATTRIBUTES];uint32_tuniform_buffer_count;"
     "uint32_tsampled_texture_count;uint32_tstorage_buffer_count;}SageGpuGraphicsPipelineDesc;"},
    {"sage_gpu.h", "typedef struct SageGpuRenderPassDesc {", "} SageGpuRenderPassDesc;",
     "typedefstructSageGpuRenderPassDesc{uint32_tcolor_attachment_count;SageGpuAttachmentDesccolor_"
     "attachments[SAGE_GPU_MAX_COLOR_ATTACHMENTS];int32_thas_depth_attachment;SageGpuAttachmentDescdepth_"
     "attachment;uint32_tsubpass_count;SageGpuSubpassDescsubpasses[SAGE_GPU_MAX_SUBPASSES];}"
     "SageGpuRenderPassDesc;"},
    {"sage_gpu.h", "typedef struct SageGpuRenderPassBegin {", "} SageGpuRenderPassBegin;",
     "typedefstructSageGpuRenderPassBegin{SageGpuRenderPassrender_pass;int32_tuse_swapchain;uint32_tcolor_"
     "texture_count;SageGpuTexturecolor_textures[SAGE_GPU_MAX_COLOR_ATTACHMENTS];SageGpuTexturedepth_texture;"
     "SageGpuClearValuecolor_clears[SAGE_GPU_MAX_COLOR_ATTACHMENTS];SageGpuClearValuedepth_clear;int32_"
     "twidth;int32_theight;SageGpuSwapchainswapchain;}SageGpuRenderPassBegin;"},
    {"sage_gpu.h", "typedef struct SageGpuTextureDesc {", "} SageGpuTextureDesc;",
     "typedefstructSageGpuTextureDesc{uint32_twidth;uint32_theight;uint32_tmip_levels;SageGpuFormatformat;"
     "uint32_tusage;}SageGpuTextureDesc;"},
    {"sage_gpu.h", "SageResult sage_gpu_buffer_create(", ";",
     "SageResultsage_gpu_buffer_create(SageGpuDevice*device,constSageGpuBufferDesc*desc,SageGpuBuffer*out_"
     "buffer);"},
    {"sage_gpu.h", "void sage_gpu_buffer_destroy(", ";",
     "voidsage_gpu_buffer_destroy(SageGpuDevice*device,SageGpuBufferbuffer);"},
    {"sage_gpu.h", "SageResult sage_gpu_buffer_upload(", ";",
     "SageResultsage_gpu_buffer_upload(SageGpuDevice*device,SageGpuBufferbuffer,uint64_toffset_bytes,"
     "constvoid*data,uint64_tsize_bytes);"},
    {"sage_gpu.h", "SageResult sage_gpu_shader_create(", ";",
     "SageResultsage_gpu_shader_create(SageGpuDevice*device,constSageGpuShaderDesc*desc,SageGpuShader*out_"
     "shader);"},
    {"sage_gpu.h", "void sage_gpu_shader_destroy(", ";",
     "voidsage_gpu_shader_destroy(SageGpuDevice*device,SageGpuShadershader);"},
    {"sage_gpu.h", "SageResult sage_gpu_graphics_pipeline_create(", ";",
     "SageResultsage_gpu_graphics_pipeline_create(SageGpuDevice*device,constSageGpuGraphicsPipelineDesc*desc,"
     "SageGpuPipeline*out_pipeline);"},
    {"sage_gpu.h", "void sage_gpu_pipeline_destroy(", ";",
     "voidsage_gpu_pipeline_destroy(SageGpuDevice*device,SageGpuPipelinepipeline);"},
    {"sage_gpu.h", "SageResult sage_gpu_cmd_bind_pipeline(", ";",
     "SageResultsage_gpu_cmd_bind_pipeline(SageGpuDevice*device,SageGpuPipelinepipeline);"},
    {"sage_gpu.h", "SageResult sage_gpu_cmd_push_constants(", ";",
     "SageResultsage_gpu_cmd_push_constants(SageGpuDevice*device,constvoid*data,uint32_tsize_bytes);"},
    {"sage_gpu.h", "SageResult sage_gpu_cmd_bind_vertex_buffer(", ";",
     "SageResultsage_gpu_cmd_bind_vertex_buffer(SageGpuDevice*device,SageGpuBufferbuffer,uint64_toffset_"
     "bytes);"},
    {"sage_gpu.h", "SageResult sage_gpu_cmd_bind_index_buffer(", ";",
     "SageResultsage_gpu_cmd_bind_index_buffer(SageGpuDevice*device,SageGpuBufferbuffer,uint64_toffset_bytes,"
     "SageGpuIndexTypeindex_type);"},
    {"sage_gpu.h", "SageResult sage_gpu_cmd_bind_uniform_buffer(", ";",
     "SageResultsage_gpu_cmd_bind_uniform_buffer(SageGpuDevice*device,uint32_tbinding,SageGpuBufferbuffer);"},
    {"sage_gpu.h", "SageResult sage_gpu_cmd_draw_indexed(", ";",
     "SageResultsage_gpu_cmd_draw_indexed(SageGpuDevice*device,uint32_tindex_count,uint32_tinstance_count,"
     "uint32_tfirst_index,int32_tvertex_offset,uint32_tfirst_instance);"},
};
} // namespace lab::sage_v1::gpu_scene
