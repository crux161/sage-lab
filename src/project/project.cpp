// SPDX-License-Identifier: MPL-2.0
#include "project.hpp"
#include <openssl/rand.h>
#include <algorithm>
#include <cctype>
#include <set>
#include <stdexcept>
namespace lab {
namespace {
namespace fs = std::filesystem;
void require(bool b, const std::string& s) { if (!b) throw std::runtime_error(s); }
std::string uid() {
    unsigned char bytes[16]; require(RAND_bytes(bytes,16)==1,"Cannot create asset identity");
    std::string s; for (auto b:bytes) { s += "0123456789abcdef"[b>>4]; s += "0123456789abcdef"[b&15]; } return s;
}
fs::path checked(const fs::path& root, const std::string& text, bool mustExist) {
    fs::path rel = relativePath(text), at = root;
    for (const auto& part:rel) { at /= part; require(!fs::is_symlink(fs::symlink_status(at)),"Symlinks are not supported in project paths: " + at.string()); }
    if (mustExist) require(fs::is_regular_file(at),"Missing asset source: " + at.string());
    return at;
}
std::string kind(const fs::path& path) {
    auto ext=path.extension().string(); for(auto& c:ext)c=char(std::tolower((unsigned char)c));
    if(ext==".gltf" || ext==".glb") return "mesh";
    if(ext==".png" || ext==".jpg" || ext==".jpeg" || ext==".tga" || ext==".hdr")return "texture";
    if(ext==".ini")return path.stem().extension()==".mat" ? "material" : "schema";
    if(ext==".scene")return "scene";
    if(ext==".sage" || ext==".sagescript")return "script";
    return "blob";
}
}
Project Project::create(const fs::path& path,const std::string& title,const std::string& sdk,const std::string& tool) {
    require(!title.empty() && title.size()<=128,"Project name must contain 1–128 bytes");
    require(!sdk.empty(),"Choose an engine SDK before creating a project");
    Project p; p.manifest=fs::absolute(path).lexically_normal();
    require(p.manifest.extension()==".sagelab","Project files must use .sagelab");
    require(!fs::exists(p.manifest),"A project already exists at this path");
    require(fs::is_directory(p.root()),"Choose an existing project folder");
    p.name=title; p.sdkId=sdk; p.toolchainId=tool; p.save(); return p;
}
void Project::save() const {
    Json j=Json::object(); j.set("schema_version",Json::number(1)); j.set("name",Json::text(name));
    j.set("sdk_id",Json::text(sdkId)); j.set("toolchain_id",Json::text(toolchainId));
    if(!startupScript.empty())j.set("startup_script",Json::text(startupScript));
    Json list=Json::array();
    for(auto& a:assets) {
        Json v=Json::object(); v.set("id",Json::text(a.id)); v.set("name",Json::text(a.name));
        v.set("kind",Json::text(a.kind)); v.set("source",Json::text(a.source)); v.set("virtual_path",Json::text(a.virtualPath));
        Json deps=Json::array(); for(auto& d:a.dependencies)deps.append(Json::text(d)); v.set("dependencies",deps); list.append(v);
    }
    j.set("assets",list);
    auto tmp=manifest; tmp += "."+uid()+".tmp";
    try { writeText(tmp,j.dump()+"\n"); fs::rename(tmp,manifest); }
    catch(...) { std::error_code ec; fs::remove(tmp,ec); throw; }
}
Project Project::open(const fs::path& path) {
    Project p; p.manifest=fs::absolute(path).lexically_normal();
    require(!fs::is_symlink(p.manifest),"Project manifests cannot be symbolic links");
    auto j=Json::parse(readText(p.manifest)); require(j.at("schema_version").integer()==1,"Unsupported project version");
    p.name=j.at("name").string(); p.sdkId=j.at("sdk_id").string(); p.toolchainId=j.at("toolchain_id").string();
    require(!p.name.empty() && p.name.size()<=128 && !p.sdkId.empty(),"Invalid project identity");
    if(j.has("startup_script"))p.startupScript=j.at("startup_script").string();
    std::set<std::string> ids,paths;
    for(auto v:j.at("assets").elements()) {
        require(p.assets.size()<10000,"Project asset limit exceeded");
        ProjectAsset a{v.at("id").string(),v.at("name").string(),v.at("kind").string(),v.at("source").string(),v.at("virtual_path").string(),{}};
        require(a.id.size()==32 && a.id.find_first_not_of("0123456789abcdef")==std::string::npos,"Invalid asset identity");
        require(ids.insert(a.id).second,"Duplicate asset identity");
        require(a.kind=="mesh" || a.kind=="texture" || a.kind=="material" || a.kind=="schema" || a.kind=="scene" || a.kind=="script" || a.kind=="blob","Unsupported importer kind");
        (void)checked(p.root(),a.source,false); (void)relativePath(a.virtualPath);
        std::string folded=a.virtualPath; for(auto& c:folded)c=char(std::tolower((unsigned char)c));
        require(paths.insert(folded).second,"Duplicate asset virtual path");
        for(auto d:v.at("dependencies").elements()) { require(a.dependencies.size()<4096,"Too many source dependencies"); auto t=d.string(); (void)checked(p.root(),t,false); a.dependencies.push_back(t); }
        p.assets.push_back(std::move(a));
    }
    if(!p.startupScript.empty()) require(std::any_of(p.assets.begin(),p.assets.end(),[&](const auto& a){return a.id==p.startupScript && a.kind=="script";}),"Startup script is not a project script asset");
    return p;
}
fs::path Project::sourcePath(const ProjectAsset& a) const { return checked(root(),a.source,true); }
void Project::importAsset(const fs::path& path) {
    require(assets.size()<10000,"Project asset limit exceeded");
    auto source=fs::absolute(path).lexically_normal();
    require(fs::is_regular_file(source) && !fs::is_symlink(source),"Choose a regular source file");
    ProjectAsset a; a.id=uid(); a.name=source.filename().string(); a.kind=kind(source);
    a.virtualPath=a.kind+"/"+a.id; a.source="Sources/"+a.id+"/"+a.name;
    std::vector<fs::path> files{source.filename()};
    auto ext=source.extension().string(); for(auto& c:ext)c=char(std::tolower((unsigned char)c));
    if(a.kind=="mesh" && ext!=".glb") {
        auto gltf=Json::parse(readText(source));
        for(const auto* group:{"buffers","images"}) if(gltf.has(group)) for(auto v:gltf.at(group).elements()) {
            if(!v.has("uri")) continue;
            auto uri=v.at("uri").string(); if(uri.rfind("data:",0)==0)continue;
            require(uri.find('%')==std::string::npos && uri.find('?')==std::string::npos && uri.find('#')==std::string::npos,
                    "Use plain relative file paths for glTF dependencies (encoded or URL paths are unsupported)");
            auto rel=relativePath(uri); (void)checked(source.parent_path(),uri,true);
            if(std::find(files.begin(),files.end(),rel)==files.end()) files.push_back(rel);
            require(files.size()<=4096,"Too many glTF dependencies");
        }
    }
    auto folder=checked(root(),"Sources/"+a.id,false);
    require(!fs::exists(folder),"Asset folder already exists");
    uint64_t total=0; for(auto& f:files) { auto n=fs::file_size(source.parent_path()/f); require(n<=uint64_t(2)*1024*1024*1024,"Source file exceeds 2 GiB"); total+=n; require(total<=uint64_t(4)*1024*1024*1024,"Import exceeds 4 GiB"); }
    try {
        fs::create_directories(folder);
        for(auto& f:files) {
            auto dest=folder/f; fs::create_directories(dest.parent_path()); fs::copy_file(source.parent_path()/f,dest);
            a.dependencies.push_back(fs::relative(dest,root()).generic_string());
        }
        assets.push_back(a);
        try { save(); } catch(...) { assets.pop_back(); throw; }
    } catch(...) { std::error_code ec; fs::remove_all(folder,ec); throw; }
}
const ProjectAsset& Project::createScene(const std::string& title,const std::vector<uint8_t>& scene) {
    require(assets.size()<10000,"Project asset limit exceeded");
    require(!title.empty() && title.size()<=64,"Scene names must contain 1–64 bytes");
    for(unsigned char c:title)require(std::isalnum(c) || c==' ' || c=='-' || c=='_' || c>=0x80,"Scene names may use letters, digits, spaces, '-' and '_'");
    require(title.front()!=' ' && title.back()!=' ',"Scene names cannot start or end with a space");
    require(scene.size()>=8 && std::equal(scene.begin(),scene.begin()+8,"SAGEBIN1"),"Scene data must be SAGEBIN1");
    ProjectAsset a; a.id=uid(); a.name=title+".scene"; a.kind="scene";
    auto folded=[](std::string v){for(auto& c:v)c=char(std::tolower((unsigned char)c));return v;};
    for(const auto& existing:assets)require(existing.kind!="scene" || folded(existing.name)!=folded(a.name),"This project already has a scene named "+title);
    a.virtualPath="scene/"+a.id; a.source="Sources/"+a.id+"/"+a.name; a.dependencies={a.source};
    auto folder=checked(root(),"Sources/"+a.id,false);
    require(!fs::exists(folder),"Asset folder already exists");
    try {
        fs::create_directories(folder);
        writeText(folder/a.name,std::string(scene.begin(),scene.end()));
        assets.push_back(a);
        try { save(); } catch(...) { assets.pop_back(); throw; }
    } catch(...) { std::error_code ec; fs::remove_all(folder,ec); throw; }
    return assets.back();
}
void Project::validateSources() const {
    for(const auto& a:assets) {
        auto source=sourcePath(a);
        for(const auto& d:a.dependencies)(void)checked(root(),d,true);
        auto ext=source.extension().string(); for(auto& c:ext)c=char(std::tolower((unsigned char)c));
        if(ext==".gltf") {
            auto gltf=Json::parse(readText(source));
            for(const auto* group:{"buffers","images"})if(gltf.has(group))for(auto v:gltf.at(group).elements()) {
                if(!v.has("uri"))continue;
                auto uri=v.at("uri").string();if(uri.rfind("data:",0)==0)continue;
                require(uri.find('%')==std::string::npos && uri.find('?')==std::string::npos && uri.find('#')==std::string::npos,"Unsupported glTF URI");
                (void)checked(source.parent_path(),uri,true);
            }
        }
    }
}
void Project::removeAsset(const std::string& id) {
    auto previousScript=startupScript; if(startupScript==id)startupScript.clear();
    auto before=assets; assets.erase(std::remove_if(assets.begin(),assets.end(),[&](const auto& a){return a.id==id;}),assets.end());
    try { save(); } catch(...) { assets=std::move(before); startupScript=previousScript; throw; }
}
}
