// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstddef>
#include <cstdint>

// Frozen, editor-owned declarations for the SAGE ABI 1 schema reflection
// surface (S4: SCHM + META, value validation, engine type schemas) and the
// pieces of the asset manager and pack compiler used to compile project schema
// sources. No SDK headers are included; sage_schema.cpp compares each layout
// below with the installed SDK's own header text before resolving any symbol.
namespace lab::sage_v1::schema {
using Result = int32_t;
using AssetHandle = uint64_t;
struct Manager;
struct Vfs;
struct PackContext;
struct StructDesc { uint64_t nameHash, layoutSig; uint32_t stride, instanceCount, dataOffset, firstField, fieldCount, reserved; };
struct FieldDesc { uint64_t nameHash; uint32_t offset; uint16_t type, reserved; };
constexpr uint32_t NoString = UINT32_MAX;
struct StructMeta { uint32_t name, display, tooltip, category, flags, reserved[3]; };
struct FieldMeta {
    uint32_t name, display, units, tooltip, category, flags;
    double min, max, step, defaultValue;
    uint32_t firstChoice, choiceCount, assetType, reserved;
};
struct EnumChoice { uint32_t label, reserved; uint64_t value; };
struct View {
    uint32_t structCount; const StructDesc* structs;
    uint32_t fieldCount; const FieldDesc* fields;
    const uint8_t* data; size_t dataSize;
    const char* strings; size_t stringsSize;
    const StructMeta* structMeta; const FieldMeta* fieldMeta;
    const EnumChoice* choices; uint32_t choiceCount;
};
struct Allocator {
    void* (*alloc)(size_t, void*);
    void* (*realloc)(void*, size_t, void*);
    void (*free)(void*, void*);
    void* user;
};
struct ManagerConfig { uint32_t maxAssets; void* jobPool; uint32_t textureMipBias; };
using Diag = void (*)(int32_t severity, const char* file, uint32_t line, const char* message, void* user);
using Progress = int (*)(uint32_t completed, uint32_t total, const char* current, void* user);
struct PackConfig {
    const char *cacheDir, *glslc;
    uint32_t workers;
    int32_t debugTrailer, stripMeta;
    Diag diag; void* diagUser;
    Progress progress; void* progressUser;
};
struct PackStats { uint32_t total, rebuilt, cached, emitted, chunks; uint64_t raw, compressed, bytes; int32_t cancelled; };
constexpr uint32_t AssetSchema = 8;     // SAGE_ASSET_SCHEMA
constexpr int32_t DiagError = 2;        // SAGE_PACK_LOG_ERROR

static_assert(sizeof(StructDesc) == 40 && sizeof(FieldDesc) == 16, "SAGE ABI 1 schema layout");
static_assert(sizeof(StructMeta) == 32 && sizeof(EnumChoice) == 16, "SAGE ABI 1 schema layout");
static_assert(offsetof(FieldMeta, min) == 24 && offsetof(FieldMeta, firstChoice) == 56 && sizeof(FieldMeta) == 72, "SAGE ABI 1 schema layout");
static_assert(offsetof(View, data) == 32 && offsetof(View, structMeta) == 64 && offsetof(View, choiceCount) == 88 && sizeof(View) == 96,
              "SAGE ABI 1 schema layout");
static_assert(sizeof(ManagerConfig) == 24 && sizeof(PackConfig) == 64 && sizeof(PackStats) == 56, "SAGE ABI 1 pack layout");

// Normalized (comment- and whitespace-free) declarations from SAGE 0.14 S4 headers.
struct Declaration { const char* header; const char* begin; const char* end; const char* text; };
inline constexpr Declaration declarations[] = {
    {"sage_asset.h", "typedef enum SageSchemaFieldType {", "} SageSchemaFieldType;",
     "typedefenumSageSchemaFieldType{SAGE_SCHEMA_FIELD_U32=1,SAGE_SCHEMA_FIELD_I32=2,SAGE_SCHEMA_FIELD_F32=3,SAGE_SCHEMA_FIELD_STR=4,"
     "SAGE_SCHEMA_FIELD_U64=5,SAGE_SCHEMA_FIELD_BOOL=6,SAGE_SCHEMA_FIELD_I64=7,SAGE_SCHEMA_FIELD_F64=8,SAGE_SCHEMA_FIELD_VEC2=9,"
     "SAGE_SCHEMA_FIELD_VEC3=10,SAGE_SCHEMA_FIELD_VEC4=11,SAGE_SCHEMA_FIELD_QUAT=12,SAGE_SCHEMA_FIELD_COLOR_RGB=13,"
     "SAGE_SCHEMA_FIELD_COLOR_RGBA=14,SAGE_SCHEMA_FIELD_ENUM_U32=15,SAGE_SCHEMA_FIELD_FLAGS_U32=16,SAGE_SCHEMA_FIELD_GUID=17,"
     "SAGE_SCHEMA_FIELD_ASSET_REF=18}SageSchemaFieldType;"},
    {"sage_asset.h", "typedef struct SageSchemaStructDesc {", "} SageSchemaStructDesc;",
     "typedefstructSageSchemaStructDesc{uint64_tname_hash;uint64_tlayout_sig;uint32_tstride;uint32_tinstance_count;"
     "uint32_tdata_offset;uint32_tfirst_field;uint32_tfield_count;uint32_treserved;}SageSchemaStructDesc;"},
    {"sage_asset.h", "typedef struct SageSchemaFieldDesc {", "} SageSchemaFieldDesc;",
     "typedefstructSageSchemaFieldDesc{uint64_tname_hash;uint32_toffset;uint16_tfield_type;uint16_treserved;}SageSchemaFieldDesc;"},
    {"sage_asset.h", "#define SAGE_SCHEMA_NO_STRING", "UINT32_MAX", "#defineSAGE_SCHEMA_NO_STRINGUINT32_MAX"},
    {"sage_asset.h", "typedef enum SageSchemaHintFlags {", "} SageSchemaHintFlags;",
     "typedefenumSageSchemaHintFlags{SAGE_SCHEMA_HINT_READONLY=1u<<0,SAGE_SCHEMA_HINT_HIDDEN=1u<<1,SAGE_SCHEMA_HINT_SLIDER=1u<<2,"
     "SAGE_SCHEMA_HINT_COLOR_SRGB=1u<<3,SAGE_SCHEMA_HINT_COLOR_LINEAR=1u<<4,SAGE_SCHEMA_HINT_COLOR_HDR=1u<<5,"
     "SAGE_SCHEMA_HINT_ANGLE_RAD_AS_DEG=1u<<6,SAGE_SCHEMA_HINT_ASSET_TYPE_FILTER=1u<<7}SageSchemaHintFlags;"},
    {"sage_asset.h", "typedef struct SageSchemaStructMeta {", "} SageSchemaStructMeta;",
     "typedefstructSageSchemaStructMeta{uint32_tname_off;uint32_tdisplay_name_off;uint32_ttooltip_off;uint32_tcategory_off;"
     "uint32_tflags;uint32_treserved[3];}SageSchemaStructMeta;"},
    {"sage_asset.h", "typedef struct SageSchemaFieldMeta {", "} SageSchemaFieldMeta;",
     "typedefstructSageSchemaFieldMeta{uint32_tname_off;uint32_tdisplay_name_off;uint32_tunits_off;uint32_ttooltip_off;"
     "uint32_tcategory_off;uint32_tflags;doublemin_value;doublemax_value;doublestep;doubledefault_value;uint32_tfirst_enum_choice;"
     "uint32_tenum_choice_count;uint32_tasset_type_filter;uint32_treserved;}SageSchemaFieldMeta;"},
    {"sage_asset.h", "typedef struct SageSchemaEnumChoice {", "} SageSchemaEnumChoice;",
     "typedefstructSageSchemaEnumChoice{uint32_tlabel_off;uint32_treserved;uint64_tvalue;}SageSchemaEnumChoice;"},
    {"sage_asset.h", "typedef struct SageSchemaView {", "} SageSchemaView;",
     "typedefstructSageSchemaView{uint32_tstruct_count;constSageSchemaStructDesc*structs;uint32_tfield_count;"
     "constSageSchemaFieldDesc*fields;constuint8_t*data_bytes;size_tdata_size;constchar*string_table;size_tstring_table_size;"
     "constSageSchemaStructMeta*struct_meta;constSageSchemaFieldMeta*field_meta;constSageSchemaEnumChoice*enum_choices;"
     "uint32_tenum_choice_count;}SageSchemaView;"},
    {"sage_asset.h", "SageResult sage_schema_parse(", ";",
     "SageResultsage_schema_parse(constuint8_t*bytes,size_tsize,SageSchemaView*out_view);"},
    {"sage_asset.h", "SageResult sage_schema_validate(", ";", "SageResultsage_schema_validate(constSageSchemaView*schema);"},
    {"sage_asset.h", "SageResult sage_schema_validate_value(", ";",
     "SageResultsage_schema_validate_value(constSageSchemaFieldMeta*meta,constSageSchemaEnumChoice*choices,uint32_tchoice_count,"
     "SageSchemaFieldTypetype,constvoid*value);"},
    {"sage_asset.h", "uint32_t sage_schema_builtin_count(", ";", "uint32_tsage_schema_builtin_count(void);"},
    {"sage_asset.h", "SageResult sage_schema_builtin_name(", ";", "SageResultsage_schema_builtin_name(uint32_tindex,constchar**out_name);"},
    {"sage_asset.h", "SageResult sage_schema_builtin_serialize(", ";",
     "SageResultsage_schema_builtin_serialize(constchar*type_name,constSageAllocator*allocator,uint8_t**out_bytes,size_t*out_size);"},
    {"sage_asset.h", "typedef uint64_t SageAssetHandle", ";", "typedefuint64_tSageAssetHandle;"},
    {"sage_asset.h", "typedef enum SageAssetType {", "} SageAssetType;",
     "typedefenumSageAssetType{SAGE_ASSET_BLOB=0,SAGE_ASSET_SHADER=1,SAGE_ASSET_TEXTURE=2,SAGE_ASSET_MESH=3,SAGE_ASSET_AUDIO=4,"
     "SAGE_ASSET_SCENE=5,SAGE_ASSET_SUBPACK=6,SAGE_ASSET_AUDIO_BANK=7,SAGE_ASSET_SCHEMA=8,SAGE_ASSET_TEXSTORE=9,SAGE_ASSET_COLLIDER=10,"
     "SAGE_ASSET_MATERIAL=11,SAGE_ASSET_IBL=12,SAGE_ASSET_VOLUME=13}SageAssetType;"},
    {"sage_asset.h", "typedef struct SageAssetManagerConfig {", "} SageAssetManagerConfig;",
     "typedefstructSageAssetManagerConfig{uint32_tmax_assets;SageJobPool*job_pool;uint32_ttexture_mip_bias;}SageAssetManagerConfig;"},
    {"sage_asset.h", "SageAssetManagerConfig sage_asset_manager_config_default(", ";",
     "SageAssetManagerConfigsage_asset_manager_config_default(void);"},
    {"sage_asset.h", "SageAssetManager* sage_asset_manager_create(", ";",
     "SageAssetManager*sage_asset_manager_create(constSageAssetManagerConfig*config,constSageAllocator*allocator);"},
    {"sage_asset.h", "void sage_asset_manager_destroy(", ";", "voidsage_asset_manager_destroy(SageAssetManager*manager);"},
    {"sage_asset.h", "SageResult sage_asset_mount_pack(", ";",
     "SageResultsage_asset_mount_pack(SageAssetManager*manager,constSageVfs*vfs,constchar*pack_path);"},
    {"sage_asset.h", "SageResult sage_asset_load(", ";",
     "SageResultsage_asset_load(SageAssetManager*manager,constchar*path,SageAssetTypeexpected_type,SageAssetHandle*out_handle);"},
    {"sage_asset.h", "SageResult sage_asset_get_blob(", ";",
     "SageResultsage_asset_get_blob(constSageAssetManager*manager,SageAssetHandlehandle,constuint8_t**out_bytes,size_t*out_size);"},
    {"sage_asset.h", "SageResult sage_asset_release(", ";", "SageResultsage_asset_release(SageAssetManager*manager,SageAssetHandlehandle);"},
    {"sage_platform.h", "typedef struct SageAllocator {", "} SageAllocator;",
     "typedefstructSageAllocator{void*(*alloc)(size_tsize,void*user_data);void*(*realloc)(void*ptr,size_tsize,void*user_data);"
     "void(*free)(void*ptr,void*user_data);void*user_data;}SageAllocator;"},
    {"sage_platform.h", "SageVfs* sage_vfs_stdio_create(", ";", "SageVfs*sage_vfs_stdio_create(constchar*root_dir,constSageAllocator*allocator);"},
    {"sage_platform.h", "void sage_vfs_destroy(", ";", "voidsage_vfs_destroy(SageVfs*vfs);"},
    {"sage_pack.h", "typedef struct SagePackConfig {", "} SagePackConfig;",
     "typedefstructSagePackConfig{constchar*cache_dir;constchar*glslc_path;uint32_tworker_threads;int32_twrite_debug_trailer;"
     "int32_tstrip_meta;SagePackDiagFndiag_fn;void*diag_user_data;SagePackProgressFnprogress_fn;void*progress_user_data;}SagePackConfig;"},
    {"sage_pack.h", "typedef void (*SagePackDiagFn)", ";",
     "typedefvoid(*SagePackDiagFn)(SagePackLogSeverityseverity,constchar*file,uint32_tline,constchar*message,void*user_data);"},
    {"sage_pack.h", "typedef int (*SagePackProgressFn)", ";",
     "typedefint(*SagePackProgressFn)(uint32_tcompleted,uint32_ttotal,constchar*current_asset,void*user_data);"},
    {"sage_pack.h", "typedef struct SagePackBuildStats {", "} SagePackBuildStats;",
     "typedefstructSagePackBuildStats{uint32_ttotal_entries;uint32_trebuilt_entries;uint32_tcached_entries;uint32_temitted_entries;"
     "uint32_tchunk_count;uint64_traw_payload_bytes;uint64_tcompressed_payload_bytes;uint64_toutput_file_bytes;int32_tcancelled;}SagePackBuildStats;"},
    {"sage_pack.h", "SagePackContext* sage_pack_context_create(", ";", "SagePackContext*sage_pack_context_create(constSagePackConfig*config);"},
    {"sage_pack.h", "void sage_pack_context_destroy(", ";", "voidsage_pack_context_destroy(SagePackContext*ctx);"},
    {"sage_pack.h", "SageResult sage_pack_add_schema(", ";",
     "SageResultsage_pack_add_schema(SagePackContext*ctx,constchar*vpath,constchar*ini_path);"},
    {"sage_pack.h", "SageResult sage_pack_build(", ";",
     "SageResultsage_pack_build(SagePackContext*ctx,constchar*output_pack_path,constchar*optional_patch_base_path,"
     "SagePackBuildStats*out_stats);"},
};
}
