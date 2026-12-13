# Third-Party Submodules

External dependencies live in `third_party/` as **Git submodules** pinned to
explicit upstream commits/tags. Every dependency stored here must remain
**permissively licensed** and retain its upstream license file. Update the table
below whenever bumping a submodule revision.

Engine SDKs (such as `sage-sdk/`) are **not** vendored here — they are imported
externally as versioned release artifacts.

| Directory | Upstream | Revision | Tracking Branch | License | License File | Scope |
| --- | --- | --- | --- | --- | --- | --- |
| `imgui/` | <https://github.com/ocornut/imgui> | `144727fad6ded3055d388dadc4072c9c25ee1891` (`v1.93.1-docking`) | `docking` | MIT | `imgui/LICENSE.txt` | Desktop UI (`sagelab_imgui`) |
| `SDL/` | <https://github.com/libsdl-org/SDL> | `4efb4a0d95e8187a77f2574d197e6843e483c5bf` (`release-3.4.22`) | `release-3.4.x` | zlib | `SDL/LICENSE.txt` | Windowing, input, native file dialogs (`SDL3::SDL3`) |
| `stb/` | <https://github.com/nothings/stb> | `6b5799bae8a1fe3792691ef4b72ae26434c3e799` | `master` | MIT (dual MIT/public-domain; MIT chosen) | `stb/LICENSE` | Image decoding for asset thumbnails (`sagelab_core`) |

## Notes

- **`imgui/`** tracks upstream's `docking` branch and is pinned to the tagged
  `v1.93.1-docking` release. `third_party/CMakeLists.txt` compiles the core
  sources alongside `backends/imgui_impl_sdl3.cpp` (and
  `backends/imgui_impl_vulkan.cpp` when Vulkan headers are detected and
  `SAGELAB_ENABLE_VULKAN=ON`).
- **`SDL/`** is pinned to `release-3.4.22` on the `release-3.4.x` line. It is
  built with tests and examples disabled by default. Set
  `-DSAGELAB_USE_SYSTEM_SDL3=ON` to link against a preinstalled system SDL3
  package instead of building from the submodule.
- **`stb/`** is used only through `stb_image.h`, compiled once in
  `src/asset_browser/thumbnail.cpp` (`STB_IMAGE_IMPLEMENTATION`,
  `STBI_NO_STDIO`). It decodes user texture sources for asset-browser
  thumbnails; no other stb header is consumed.

## System dependencies

E0 also uses these permissive dependencies through installed development
packages. They are not copied into the source repository. A redistributed app
bundle must include the applicable notices for its packaged dependencies.

| Dependency | License | Use |
| --- | --- | --- |
| LibArchive | BSD-2-Clause and component notices | ZIP enumeration and bounded extraction |
| OpenSSL 3+ | Apache-2.0 | Streaming SHA-256 verification through EVP |
| json-c | MIT | Strict UTF-8 JSON parsing and settings serialization |
| Vulkan-Headers / Vulkan loader / MoltenVK | Apache-2.0 and upstream notices | GPU API declarations and installed Vulkan runtime |

ImGui's SDL renderer backend provides the SDK-free setup window. With a SAGE
SDK selected, ImGui's Vulkan backend resolves functions through the same loader
as SAGE and shares its device. No Blender or Flax code/assets are dependencies.

## Bundled NodoUI resources

`resources/nodo/` contains unmodified M PLUS 2, M PLUS 1 Code and Geist Pixel
fonts under SIL OFL 1.1, and Phosphor Regular 2.1.2 under MIT. Full upstream notices and a
source/hash manifest ship beside the assets. These resources are bundled into
the editor, so no system font installation or startup download is needed.
See [asset provenance](../resources/nodo/README.md) and the
[NodoUI specification](../docs/NODOUI.md).

## Common Submodule Commands

Initialize all submodules after cloning:

```sh
git submodule update --init --recursive
```

Verify pinned submodule revisions:

```sh
git submodule status
```
