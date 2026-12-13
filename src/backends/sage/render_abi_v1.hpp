// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "abi_v1.hpp"
#include "scene_abi_v1.hpp"
namespace lab::sage_v1::render {
struct Config {
    int32_t width, height, shadowSize, swapchain, shadows, hdr, ssao, prepass, mipBias;
};
struct Camera {
    float position[3], target[3], up[3], fov, nearPlane, farPlane;
};
struct Material {
    float color[4], metallic, roughness, emissive, ao;
    uint32_t albedo, orm, normal;
    float cutoff;
};
struct AssetConfig {
    uint32_t maxAssets;
    void *jobs;
    uint32_t mipBias;
};
struct MaterialConfig {
    uint32_t capacity;
    int32_t presets;
};
struct MaterialView {
    uint32_t count;
    const void *descriptors;
    const uint8_t *bytes;
    size_t size;
};
inline constexpr scene::Declaration declarations[] = {
    {"sage_render3d.h", "SageMaterial3D sage_r3d_material_from_desc(", ";",
     "SageMaterial3Dsage_r3d_material_from_desc(constSageMaterialDesc*desc);"},
    {"sage_asset.h", "typedef uint64_t SageAssetHandle", ";", "typedefuint64_tSageAssetHandle;"},
    {"sage_material.h", "typedef uint32_t SageMaterialHandle", ";", "typedefuint32_tSageMaterialHandle;"},
    {"sage_render3d.h", "typedef struct SageRender3DConfig {", "} SageRender3DConfig;",
     "typedefstructSageRender3DConfig{int32_twidth;int32_theight;int32_tshadow_map_size;int32_tuse_swapchain;"
     "int32_tenable_shadows;int32_tenable_hdr_post;int32_tenable_ssao;int32_tenable_depth_prepass;int32_"
     "tdisable_mip_bias_downgrade;}SageRender3DConfig;"},
    {"sage_render3d.h", "typedef struct SageCamera3D {", "} SageCamera3D;",
     "typedefstructSageCamera3D{floatposition[3];floattarget[3];floatup[3];floatfov_y_degrees;floatnear_"
     "plane;floatfar_plane;}SageCamera3D;"},
    {"sage_render3d.h", "typedef struct SageMaterial3D {", "} SageMaterial3D;",
     "typedefstructSageMaterial3D{floatbase_color[4];floatmetallic;floatroughness;floatemissive;floatao;"
     "SageTexture3Dalbedo_tex;SageTexture3Dorm_tex;SageTexture3Dnormal_tex;floatalpha_cutoff;}"
     "SageMaterial3D;"},
    {"sage_render3d.h", "SageRender3DConfig sage_r3d_config_default(", ";",
     "SageRender3DConfigsage_r3d_config_default(void);"},
    {"sage_render3d.h", "SageRender3D* sage_r3d_create(", ";",
     "SageRender3D*sage_r3d_create(SageGpuDevice*gpu,constSageRender3DConfig*config,constSageRender3DShaders*"
     "shaders,constSageAllocator*allocator);"},
    {"sage_render3d.h", "void sage_r3d_destroy(", ";", "voidsage_r3d_destroy(SageRender3D*r3d);"},
    {"sage_render3d.h", "SageResult sage_r3d_resize(", ";",
     "SageResultsage_r3d_resize(SageRender3D*r3d,int32_twidth,int32_theight);"},
    {"sage_render3d.h", "SageResult sage_r3d_mesh_create_box(", ";",
     "SageResultsage_r3d_mesh_create_box(SageRender3D*r3d,floatsx,floatsy,floatsz,SageMesh3D*out_mesh);"},
    {"sage_render3d.h", "SageResult sage_r3d_mesh_create_sphere(", ";",
     "SageResultsage_r3d_mesh_create_sphere(SageRender3D*r3d,floatradius,uint32_tstacks,uint32_tslices,"
     "SageMesh3D*out_mesh);"},
    {"sage_render3d.h", "void sage_r3d_begin_scene(", ";",
     "voidsage_r3d_begin_scene(SageRender3D*r3d,constSageCamera3D*camera,constSageSunLight3D*sun,"
     "constSagePostConfig3D*post);"},
    {"sage_render3d.h", "SageMaterial3D sage_r3d_material_default(", ";",
     "SageMaterial3Dsage_r3d_material_default(void);"},
    {"sage_render3d.h", "SageResult sage_r3d_submit_mesh(", ";",
     "SageResultsage_r3d_submit_mesh(SageRender3D*r3d,SageMesh3Dmesh,constSageTransform*transform,"
     "constSageMaterial3D*material,int32_tcast_shadow);"},
    {"sage_render3d.h", "SageResult sage_r3d_submit_mesh_mat(", ";",
     "SageResultsage_r3d_submit_mesh_mat(SageRender3D*r3d,SageMesh3Dmesh,constSageTransform*transform,"
     "SageMaterialHandlemat_handle,int32_tcast_shadow);"},
    {"sage_render3d.h", "SageResult sage_r3d_render(", ";", "SageResultsage_r3d_render(SageRender3D*r3d);"},
    {"sage_render3d.h", "SageResult sage_r3d_readback_rgba8(", ";",
     "SageResultsage_r3d_readback_rgba8(SageRender3D*r3d,uint8_t*out_rgba,int32_tstride_bytes);"},
    {"sage_render3d.h", "void sage_r3d_set_material_lib(", ";",
     "voidsage_r3d_set_material_lib(SageRender3D*r3d,constSageMaterialLib*lib);"},
    {"sage_asset.h", "typedef struct SageAssetManagerConfig {", "} SageAssetManagerConfig;",
     "typedefstructSageAssetManagerConfig{uint32_tmax_assets;SageJobPool*job_pool;uint32_ttexture_mip_bias;}"
     "SageAssetManagerConfig;"},
    {"sage_asset.h", "typedef struct SageMaterialAssetView {", "} SageMaterialAssetView;",
     "typedefstructSageMaterialAssetView{uint32_tmaterial_count;constSageMaterialDesc*materials;constuint8_t*"
     "blob_bytes;size_tblob_size;}SageMaterialAssetView;"},
    {"sage_asset.h", "SageAssetManager* sage_asset_manager_create(", ";",
     "SageAssetManager*sage_asset_manager_create(constSageAssetManagerConfig*config,constSageAllocator*"
     "allocator);"},
    {"sage_asset.h", "void sage_asset_manager_destroy(", ";",
     "voidsage_asset_manager_destroy(SageAssetManager*manager);"},
    {"sage_asset.h", "SageResult sage_asset_mount_pack(", ";",
     "SageResultsage_asset_mount_pack(SageAssetManager*manager,constSageVfs*vfs,constchar*pack_path);"},
    {"sage_asset.h", "SageResult sage_asset_load(", ";",
     "SageResultsage_asset_load(SageAssetManager*manager,constchar*path,SageAssetTypeexpected_type,"
     "SageAssetHandle*out_handle);"},
    {"sage_asset.h", "SageResult sage_asset_get_material(", ";",
     "SageResultsage_asset_get_material(constSageAssetManager*manager,SageAssetHandlehandle,"
     "SageMaterialAssetView*out_view);"},
    {"sage_material.h", "typedef struct SageMaterialLibConfig {", "} SageMaterialLibConfig;",
     "typedefstructSageMaterialLibConfig{uint32_tmax_materials;int32_tpreload_presets;}"
     "SageMaterialLibConfig;"},
    {"sage_material.h", "SageMaterialLib* sage_material_lib_create(", ";",
     "SageMaterialLib*sage_material_lib_create(constSageMaterialLibConfig*config,constSageAllocator*"
     "allocator);"},
    {"sage_material.h", "void sage_material_lib_destroy(", ";",
     "voidsage_material_lib_destroy(SageMaterialLib*lib);"},
    {"sage_material.h", "SageResult sage_material_lib_upsert(", ";",
     "SageResultsage_material_lib_upsert(SageMaterialLib*lib,constSageMaterialDesc*desc,SageMaterialHandle*"
     "out_handle);"},
    {"sage_material.h", "uint64_t sage_material_lib_revision(", ";",
     "uint64_tsage_material_lib_revision(constSageMaterialLib*lib);"},
    {"sage_platform.h", "SageVfs* sage_vfs_stdio_create(", ";",
     "SageVfs*sage_vfs_stdio_create(constchar*root_dir,constSageAllocator*allocator);"},
    {"sage_platform.h", "void sage_vfs_destroy(", ";", "voidsage_vfs_destroy(SageVfs*vfs);"},
    {"sage_gpu.h", "typedef struct SageGpuDeviceConfig {", "} SageGpuDeviceConfig;",
     "typedefstructSageGpuDeviceConfig{SageGpuBackendpreferred_backend;SageGpuPresentModepresent_mode;int32_"
     "tsurface_width;int32_tsurface_height;int32_tvsync;int32_tenable_validation;uint64_tmemory_budget_bytes;"
     "SageJobPool*job_pool;SageGpuHostHookshost;SageGpuBudgetProfilebudget_profile;uint64_twarning_budget_"
     "bytes;uint32_tmax_buffers;uint32_tmax_textures;uint32_tmax_shaders;uint32_tmax_pipelines;}"
     "SageGpuDeviceConfig;"},
    {"sage_gpu.h", "typedef struct SageGpuHostHooks {", "} SageGpuHostHooks;",
     "typedefstructSageGpuHostHooks{void*user_data;SageGpuProcAddress(*get_vk_proc_addr)(void*user_data,void*"
     "vk_instance,constchar*name);constchar*const*(*get_vk_instance_extensions)(void*user_data,uint32_t*out_"
     "count);SageResult(*create_vk_surface)(void*user_data,void*vk_instance,uint64_t*out_surface);void(*"
     "destroy_vk_surface)(void*user_data,void*vk_instance,uint64_tsurface);SageGpuProcAddress(*get_gl_proc_"
     "addr)(void*user_data,constchar*name);SageResult(*gl_make_current)(void*user_data);SageResult(*gl_swap_"
     "buffers)(void*user_data);void(*get_drawable_size)(void*user_data,int32_t*out_width,int32_t*out_height);"
     "}SageGpuHostHooks;"},
    {"sage_gpu.h", "SageGpuDeviceConfig sage_gpu_device_config_default(", ";",
     "SageGpuDeviceConfigsage_gpu_device_config_default(void);"},
    {"sage_gpu.h", "SageGpuDevice* sage_gpu_device_create(", ";",
     "SageGpuDevice*sage_gpu_device_create(constSageGpuDeviceConfig*config);"},
    {"sage_gpu.h", "void sage_gpu_device_destroy(", ";",
     "voidsage_gpu_device_destroy(SageGpuDevice*device);"},
};
} // namespace lab::sage_v1::render
