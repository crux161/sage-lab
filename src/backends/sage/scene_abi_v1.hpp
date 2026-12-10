// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstddef>
#include <cstdint>

// Frozen, editor-owned declarations for the SAGE ABI 1 scene surface (S3:
// SageGuid, hierarchy, labels, asset references, SAGEBIN1 scenes, picking).
// No SDK headers are included. sage_scene.cpp compares each layout below with
// the installed SDK's own header text before resolving any entry point.
namespace lab::sage_v1::scene {
using Result = int32_t;
using Entity = uint32_t;
struct World;
struct Guid { uint64_t lo, hi; };
struct WorldConfig { uint32_t maxEntities; float fixedStep; uint32_t maxFixedSteps; float maxFrameDelta; };
struct Transform { float position[3]; float rotation[4]; float scale[3]; };
struct RenderBinding { uint32_t shader, material, flags; };
struct PhysicsBody {
    int32_t shape; // C enum SagePhysicsShape (int-sized)
    uint32_t flags, materialTag, layer, mask;
    float mass, friction, restitution;
    float dimensions[3];
    uint64_t backendHandle; // runtime-only adapter handle; always 0 when the editor writes
};
struct AudioTrigger { uint32_t event, flags; float gain, pitch; };
struct Hierarchy { Entity parent, firstChild, nextSibling; };
struct AssetRef { Guid guid; uint32_t kind, slot; };
struct PickHit { Entity entity; Guid guid; float distance; float point[3]; float normal[3]; };
struct Allocator {
    void* (*alloc)(size_t, void*);
    void* (*realloc)(void*, size_t, void*);
    void (*free)(void*, void*);
    void* user;
};
constexpr uint32_t PickIncludeTriggers = 1u;

static_assert(sizeof(Guid) == 16 && sizeof(Transform) == 40 && sizeof(RenderBinding) == 12, "SAGE ABI 1 layout");
static_assert(sizeof(PhysicsBody) == 56 && offsetof(PhysicsBody, dimensions) == 32 && offsetof(PhysicsBody, backendHandle) == 48, "SAGE ABI 1 layout");
static_assert(sizeof(AudioTrigger) == 16 && sizeof(Hierarchy) == 12 && sizeof(AssetRef) == 24, "SAGE ABI 1 layout");
static_assert(offsetof(PickHit, guid) == 8 && offsetof(PickHit, distance) == 24 && sizeof(PickHit) == 56, "SAGE ABI 1 layout");

// Normalized (comment- and whitespace-free) declarations from SAGE 0.14 S3 headers.
struct Declaration { const char* header; const char* begin; const char* end; const char* text; };
inline constexpr Declaration declarations[] = {
    {"sage_guid.h", "typedef struct SageGuid {", "} SageGuid;", "typedefstructSageGuid{uint64_tlo;uint64_thi;}SageGuid;"},
    {"sage_ecs.h", "typedef uint32_t SageEntity", ";", "typedefuint32_tSageEntity;"},
    {"sage_ecs.h", "typedef struct SageWorldConfig {", "} SageWorldConfig;",
     "typedefstructSageWorldConfig{uint32_tmax_entities;floatfixed_step_seconds;uint32_tmax_fixed_steps_per_frame;floatmax_frame_delta_seconds;}SageWorldConfig;"},
    {"sage_ecs.h", "typedef struct SageTransform {", "} SageTransform;",
     "typedefstructSageTransform{floatposition_m[3];floatrotation_xyzw[4];floatscale[3];}SageTransform;"},
    {"sage_ecs.h", "typedef struct SageRenderBinding {", "} SageRenderBinding;",
     "typedefstructSageRenderBinding{uint32_tshader_id;uint32_tmaterial_id;uint32_tflags;}SageRenderBinding;"},
    {"sage_ecs.h", "typedef struct SagePhysicsBody {", "} SagePhysicsBody;",
     "typedefstructSagePhysicsBody{SagePhysicsShapeshape;uint32_tflags;uint32_tmaterial_tag;uint32_tcollision_layer;uint32_tcollision_mask;"
     "floatmass_kg;floatfriction;floatrestitution;floatdimensions_m[3];uint64_tbackend_handle;}SagePhysicsBody;"},
    {"sage_ecs.h", "typedef struct SageAudioTrigger {", "} SageAudioTrigger;",
     "typedefstructSageAudioTrigger{uint32_tevent_id;uint32_tflags;floatgain;floatpitch;}SageAudioTrigger;"},
    {"sage_ecs.h", "typedef struct SageHierarchy {", "} SageHierarchy;",
     "typedefstructSageHierarchy{SageEntityparent;SageEntityfirst_child;SageEntitynext_sibling;}SageHierarchy;"},
    {"sage_ecs.h", "typedef struct SageAssetRef {", "} SageAssetRef;",
     "typedefstructSageAssetRef{SageGuidguid;uint32_tkind;uint32_tslot;}SageAssetRef;"},
    {"sage_ecs.h", "typedef struct SagePickHit {", "} SagePickHit;",
     "typedefstructSagePickHit{SageEntityentity;SageGuidguid;floatdistance_m;floatpoint_m[3];floatnormal[3];}SagePickHit;"},
    {"sage_platform.h", "typedef struct SageAllocator {", "} SageAllocator;",
     "typedefstructSageAllocator{void*(*alloc)(size_tsize,void*user_data);void*(*realloc)(void*ptr,size_tsize,void*user_data);"
     "void(*free)(void*ptr,void*user_data);void*user_data;}SageAllocator;"},
    {"sage_ecs.h", "#define SAGE_DECLARE_COMPONENT_API", "*out_view)",
     "#defineSAGE_DECLARE_COMPONENT_API(name,type,view_type)\\SageResultsage_ecs_##name##_set(SageWorld*world,SageEntityentity,\\"
     "consttype*component);\\SageResultsage_ecs_##name##_remove(SageWorld*world,SageEntityentity);\\"
     "consttype*sage_ecs_##name##_get(constSageWorld*world,SageEntityentity);\\SageResultsage_ecs_##name##_view(SageWorld*world,view_type*out_view)"},
    {"sage_ecs.h", "SageEntity sage_ecs_entity_create_with_guid(", ";", "SageEntitysage_ecs_entity_create_with_guid(SageWorld*world,SageGuidguid);"},
    {"sage_ecs.h", "uint32_t sage_ecs_entity_snapshot(", ";",
     "uint32_tsage_ecs_entity_snapshot(constSageWorld*world,SageEntity*out_entities,uint32_tcapacity);"},
    {"sage_ecs.h", "SageGuid sage_ecs_entity_guid(", ";", "SageGuidsage_ecs_entity_guid(constSageWorld*world,SageEntityentity);"},
    {"sage_ecs.h", "SageResult sage_ecs_set_parent(", ";", "SageResultsage_ecs_set_parent(SageWorld*world,SageEntityentity,SageEntityparent);"},
    {"sage_ecs.h", "SageResult sage_ecs_transform_world_get(", ";",
     "SageResultsage_ecs_transform_world_get(constSageWorld*world,SageEntityentity,SageTransform*out_world);"},
    {"sage_ecs.h", "SageResult sage_ecs_asset_ref_get(", ";",
     "SageResultsage_ecs_asset_ref_get(constSageWorld*world,SageEntityentity,uint32_tindex,SageAssetRef*out_ref);"},
    {"sage_ecs.h", "SageResult sage_ecs_pick_ray(", ";",
     "SageResultsage_ecs_pick_ray(constSageWorld*world,constfloatorigin_m[3],constfloatdirection[3],floatmax_distance_m,uint32_tflags,SagePickHit*out_hit);"},
    {"sage_asset.h", "SageResult sage_scene_serialize(", ";",
     "SageResultsage_scene_serialize(SageWorld*world,constSageAllocator*allocator,uint8_t**out_bytes,size_t*out_size);"},
    {"sage_asset.h", "SageResult sage_scene_deserialize(", ";",
     "SageResultsage_scene_deserialize(constuint8_t*bytes,size_tsize,SageWorld*world,SagePhysicsWorld*physics,uint32_t*out_entity_count);"},
};
}
