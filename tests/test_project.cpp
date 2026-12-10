// SPDX-License-Identifier: MPL-2.0
#include "project/project.hpp"
#include "build/build.hpp"
#include <chrono>
#include <fstream>
#include <optional>
#include <iostream>
#include <stdexcept>
using namespace lab;
#define CHECK(x) do {if(!(x))throw std::runtime_error("Failed: " #x);}while(0)
template<class F> void rejects(F fn) { bool rejected=false;try{fn();}catch(const std::exception&){rejected=true;}CHECK(rejected); }
int main(int argc,char** argv) {
    auto root=fs::temp_directory_path()/("sagelab-project-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        fs::create_directories(root/"game");fs::create_directories(root/"external");
        std::optional<Sdk> sdk;
        Registry registry(root/"registry");if(argc==2)sdk=registry.importSdk(argv[1]);
        auto p=Project::create(root/"game/project.sagelab","Round trip",sdk?sdk->id:"test-sdk","");
        rejects([&]{Project::create(p.manifest,"Overwrite","sdk","");});
        writeText(root/"external/tuning.ini","[Tuning]\nspeed = 12.5\ncount = 4u\n");
        p.importAsset(root/"external/tuning.ini");
        const float positions[9]={0,0,0,1,0,0,0,1,0};
        std::ofstream bin(root/"external/triangle.bin",std::ios::binary);bin.write(reinterpret_cast<const char*>(positions),sizeof(positions));bin.close();
        writeText(root/"external/triangle.gltf",R"({"asset":{"version":"2.0"},"buffers":[{"uri":"triangle.bin","byteLength":36}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]}],"meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],"nodes":[{"mesh":0}],"scenes":[{"nodes":[0]}],"scene":0})");
        p.importAsset(root/"external/triangle.gltf");
        CHECK(p.assets.size()==2 && p.assets[1].dependencies.size()==2);
        auto reopened=Project::open(p.manifest);CHECK(reopened.assets[1].id==p.assets[1].id);
        auto serialized=readText(p.manifest);reopened.save();CHECK(readText(p.manifest)==serialized);
        writeText(root/"external/bad.gltf",R"({"buffers":[{"uri":"../escape.bin"}]})");
        rejects([&]{p.importAsset(root/"external/bad.gltf");});CHECK(p.assets.size()==2 && readText(p.manifest)==serialized);
        fs::create_symlink(root/"external/tuning.ini",root/"external/link.ini");
        rejects([&]{p.importAsset(root/"external/link.ini");});
        if(sdk) {
            std::atomic<bool> cancel{false};
            auto first=buildProject(p,*sdk,"",cancel);CHECK(first.total==2 && first.rebuilt==2 && first.cached==0);
            auto second=buildProject(p,*sdk,"",cancel);CHECK(second.rebuilt==0 && second.cached==2);
            writeText(p.sourcePath(p.assets[0]),"[Tuning]\nspeed = 18.5\ncount = 4u\n");
            auto third=buildProject(p,*sdk,"",cancel);CHECK(third.rebuilt==1 && third.cached==1);
            auto goodHash=sha256(third.output);
            cancel=true;rejects([&]{buildProject(p,*sdk,"",cancel);});CHECK(sha256(third.output)==goodHash);cancel=false;
            writeText(p.sourcePath(p.assets[1]),"broken gltf");
            rejects([&]{buildProject(p,*sdk,"",cancel);});CHECK(sha256(third.output)==goodHash);
            CHECK(!fs::exists(p.root()/".sage-cache/build.lock"));
            std::cout<<"SDK build: first=2 rebuilt, warm=2 cached, edit=1 rebuilt/1 cached; rollback verified\n";
        }
        auto source=p.sourcePath(p.assets[0]);p.removeAsset(p.assets[0].id);CHECK(fs::exists(source));CHECK(Project::open(p.manifest).assets.size()==1);
        auto j=Json::parse(readText(p.manifest));j.set("schema_version",Json::number(99));writeText(p.manifest,j.dump());rejects([&]{Project::open(p.manifest);});
        writeText(root/"external/model.GLB","binary glb placeholder");
        p.importAsset(root/"external/model.GLB");
        CHECK(p.assets.back().kind=="mesh" && p.assets.back().dependencies.size()==1);
        CHECK(Project::open(p.manifest).assets.size()==p.assets.size());
        fs::remove_all(root);std::cout<<"Project regressions passed\n";return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<"\nFixture: "<<root<<"\n";return 1;}
}
