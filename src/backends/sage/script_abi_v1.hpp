// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "play_abi_v1.hpp"
namespace lab::sage_v1::script {
struct Value {
    int32_t type;
    double number;
    char text[128];
};
struct Config {
    uint32_t instructions, fibers;
};
using Native = Value (*)(void *, uint32_t, const Value *, void *);
static_assert(sizeof(Value) == 144 && offsetof(Value, number) == 8 && offsetof(Value, text) == 16);
inline constexpr scene::Declaration declarations[] = {
    {"sage_script.h", "#define SAGE_SCRIPT_MAX_STR_LEN", "typedef enum SageScriptValType {",
     "#defineSAGE_SCRIPT_MAX_STR_LEN128utypedefenumSageScriptValType{"},
    {"sage_script.h", "typedef enum SageScriptValType {", "} SageScriptValType;",
     "typedefenumSageScriptValType{SAGE_SCRIPT_VAL_NIL=0,SAGE_SCRIPT_VAL_NUMBER=1,SAGE_SCRIPT_VAL_STRING=2}"
     "SageScriptValType;"},
    {"sage_script.h", "typedef struct SageScriptValue {", "} SageScriptValue;",
     "typedefstructSageScriptValue{SageScriptValTypetype;doublenumber;charstr[SAGE_SCRIPT_MAX_STR_LEN];}"
     "SageScriptValue;"},
    {"sage_script.h", "typedef struct SageScriptConfig {", "} SageScriptConfig;",
     "typedefstructSageScriptConfig{uint32_tmax_instructions_per_tick;uint32_tmax_fibers;}SageScriptConfig;"},
    {"sage_script.h", "SageScriptVm* sage_script_vm_create(", ";",
     "SageScriptVm*sage_script_vm_create(constSageScriptConfig*config,constSageAllocator*allocator);"},
    {"sage_script.h", "void sage_script_vm_destroy(", ";", "voidsage_script_vm_destroy(SageScriptVm*vm);"},
    {"sage_script.h", "SageResult sage_script_register_native(", ";",
     "SageResultsage_script_register_native(SageScriptVm*vm,constchar*name,SageScriptNativeFnfn,void*user_"
     "data);"},
    {"sage_script.h", "SageResult sage_script_load_source(", ";",
     "SageResultsage_script_load_source(SageScriptVm*vm,constchar*module_name,constchar*source_text);"},
    {"sage_script.h", "SageFiberId sage_script_spawn_fiber(", ";",
     "SageFiberIdsage_script_spawn_fiber(SageScriptVm*vm,constchar*fn_name);"},
    {"sage_script.h", "void sage_script_tick(", ";",
     "voidsage_script_tick(SageScriptVm*vm,floatdt_seconds);"},
    {"sage_script.h", "uint32_t sage_script_global_count(", ";",
     "uint32_tsage_script_global_count(constSageScriptVm*vm);"},
    {"sage_script.h", "SageResult sage_script_global_at(", ";",
     "SageResultsage_script_global_at(constSageScriptVm*vm,uint32_tindex,constchar**out_name,SageScriptValue*"
     "out_value);"},
    {"sage_script.h", "SageResult sage_script_set_global_num(", ";",
     "SageResultsage_script_set_global_num(SageScriptVm*vm,constchar*name,doublevalue);"},
    {"sage_script.h", "SageResult sage_script_set_global_str(", ";",
     "SageResultsage_script_set_global_str(SageScriptVm*vm,constchar*name,constchar*value);"},
    {"sage_script.h", "const char* sage_script_last_error(", ";",
     "constchar*sage_script_last_error(constSageScriptVm*vm);"},
};
} // namespace lab::sage_v1::script
