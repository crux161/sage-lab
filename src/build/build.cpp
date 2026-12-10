// SPDX-License-Identifier: MPL-2.0
#include "build.hpp"
#include <SDL3/SDL.h>
#include <regex>
#include <stdexcept>
namespace lab {
namespace {
struct Library {
    SDL_SharedObject *handle=nullptr;
    explicit Library(const fs::path& path) { handle=SDL_LoadObject(path.string().c_str()); if(!handle)throw std::runtime_error(SDL_GetError()); }
    ~Library(){ if(handle)SDL_UnloadObject(handle); }
    template<class T> T symbol(const char* s) { auto p=SDL_LoadFunction(handle,s); if(!p)throw std::runtime_error(std::string("SDK missing ")+s); return reinterpret_cast<T>(p); }
};
using Diag=void (*)(int32_t,const char*,uint32_t,const char*,void*);
using Progress=int (*)(uint32_t,uint32_t,const char*,void*);
struct PackConfigLegacy { const char *cache,*compiler; uint32_t workers; int32_t trailer; Diag diag; void* diagUser; Progress progress; void* progressUser; };
struct PackConfigReflect { const char *cache,*compiler; uint32_t workers; int32_t trailer,strip; Diag diag; void* diagUser; Progress progress; void* progressUser; };
struct PackStats { uint32_t total,rebuilt,cached,emitted,chunks; uint64_t raw,compressed,bytes; int32_t cancelled; };
struct BuildLock {
    fs::path path;
    explicit BuildLock(fs::path p):path(std::move(p)) { if(!fs::create_directory(path))throw std::runtime_error("Project is already building, or has a stale .sage-cache/build.lock; inspect it before retrying"); }
    ~BuildLock(){std::error_code ec;fs::remove(path,ec);}
};
struct Context { void* value; void (*destroy)(void*); ~Context(){if(value)destroy(value);} };
void ok(int result,const std::string& action) { if(result)throw std::runtime_error(action+" failed (SAGE "+std::to_string(result)+")"); }
// ABI 1 SDKs exist with and without S4's strip_meta member. Match the complete
// declaration, not just the version string; refuse unfamiliar layouts.
bool reflectedConfig(const Sdk& sdk) {
    auto header=readText(sdk.root/"include/sage/sage_pack.h");
    header=std::regex_replace(header,std::regex("/\\*[\\s\\S]*?\\*/|//[^\\n]*"),"");
    auto start=header.find("typedef struct SagePackConfig");
    auto end=header.find("} SagePackConfig;",start);
    if(start==std::string::npos || end==std::string::npos)throw std::runtime_error("SDK pack configuration layout is unknown");
    auto body=std::regex_replace(header.substr(start,end-start),std::regex("\\s+"),"");
    std::string prefix="typedefstructSagePackConfig{constchar*cache_dir;constchar*glslc_path;uint32_tworker_threads;int32_twrite_debug_trailer;";
    std::string suffix="SagePackDiagFndiag_fn;void*diag_user_data;SagePackProgressFnprogress_fn;void*progress_user_data;";
    if(body==prefix+suffix)return false;
    if(body==prefix+"int32_tstrip_meta;"+suffix)return true;
    throw std::runtime_error("This SDK has an unsupported pack configuration ABI");
}
}
BuildReport buildProject(const Project& project,const Sdk& chosen,const std::string& compiler,const std::atomic<bool>& cancel) {
    if(project.sdkId!=chosen.id)throw std::runtime_error("Build requires the SDK pinned by this project");
    project.validateSources();
    auto sdk=validateSdk(chosen.root);
    const bool reflect=reflectedConfig(sdk);
    Library engine(sdk.engineLibrary),pack(sdk.packLibrary);
    if(engine.symbol<uint32_t(*)()>("sage_sdk_abi_version")()!=1)throw std::runtime_error("Unsupported engine ABI");
    BuildReport report;
    // Generated/cache locations cannot follow a project-provided symlink.
    auto safeDir=[&](const fs::path& rel){auto p=project.root();for(const auto& part:rel){p/=part;if(fs::is_symlink(fs::symlink_status(p)))throw std::runtime_error("Build directory is a symlink");}fs::create_directories(p);return p;};
    BuildLock lock(safeDir(".sage-cache")/"build.lock");
    auto outputDir=safeDir("Build"); auto cache=safeDir(fs::path(".sage-cache")/sdk.digest);
    report.output=outputDir/"assets.sagepack";
    auto temporary=outputDir/"assets.sagepack.pending";
    if(fs::exists(temporary) || fs::is_symlink(fs::symlink_status(temporary)))throw std::runtime_error("A pending build already exists; inspect Build/assets.sagepack.pending before retrying");
    auto cacheText=cache.string();
    auto diag=+[](int32_t severity,const char* file,uint32_t line,const char* message,void* raw) {
        auto& r=*static_cast<BuildReport*>(raw);
        if(r.diagnostics.size()<2000)r.diagnostics.push_back(std::string(severity==2?"Error: ":severity==1?"Warning: ":"")+(file?file:"")+":"+std::to_string(line)+" "+(message?message:""));
    };
    auto progress=+[](uint32_t,uint32_t,const char*,void* raw){return static_cast<const std::atomic<bool>*>(raw)->load()?1:0;};
    PackConfigLegacy old{cacheText.c_str(),compiler.empty()?nullptr:compiler.c_str(),0,1,diag,&report,progress,const_cast<std::atomic<bool>*>(&cancel)};
    PackConfigReflect modern{cacheText.c_str(),compiler.empty()?nullptr:compiler.c_str(),0,1,0,diag,&report,progress,const_cast<std::atomic<bool>*>(&cancel)};
    auto create=pack.symbol<void*(*)(const void*)>("sage_pack_context_create");
    Context ctx{create(reflect?static_cast<void*>(&modern):static_cast<void*>(&old)),pack.symbol<void(*)(void*)>("sage_pack_context_destroy")};
    if(!ctx.value)throw std::runtime_error("Cannot create asset build context");
    for(auto& a:project.assets) {
        if(cancel.load())throw std::runtime_error("Build cancelled");
        auto path=project.sourcePath(a).string();
        const char* entry=a.kind=="mesh"?"sage_pack_add_mesh":a.kind=="texture"?"sage_pack_add_texture":a.kind=="material"?"sage_pack_add_material":a.kind=="schema"?"sage_pack_add_schema":a.kind=="scene"?"sage_pack_add_scene":"sage_pack_add_blob";
        ok(pack.symbol<int(*)(void*,const char*,const char*)>(entry)(ctx.value,a.virtualPath.c_str(),path.c_str()),"Register "+a.name);
    }
    PackStats stats{};
    try {
        int result=pack.symbol<int(*)(void*,const char*,const char*,PackStats*)>("sage_pack_build")(ctx.value,temporary.string().c_str(),nullptr,&stats);
        if(cancel.load() || stats.cancelled)throw std::runtime_error("Build cancelled");
        if(result)throw std::runtime_error(report.diagnostics.empty()?"Asset build failed (SAGE "+std::to_string(result)+")":report.diagnostics.back());
        fs::rename(temporary,report.output);
    } catch(...) {std::error_code ec;fs::remove(temporary,ec);throw;}
    report.total=stats.total; report.rebuilt=stats.rebuilt; report.cached=stats.cached; report.bytes=stats.bytes;
    return report;
}
}
