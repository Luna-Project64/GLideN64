# Granite

The Vulkan backend and the window system part of [Granite](https://github.com/Themaister/Granite),
MIT licence (see `LICENSE`).

The files come from the stand-alone subset of Granite, which is a part of
[parallel-rdp-standalone](https://github.com/Themaister/parallel-rdp-standalone):

- parallel-rdp-standalone commit: `34c179deb482d7a4192e70fcad3a91c60fb3b78a`
- Granite commit it was made from: `1cecd042b2619bc505c12bfdc713808386f2b54d` (file `COMMIT`)

Update: take the same folders from a newer commit, write both commits here and apply the changes
listed below.

## Changes

Every place with `DOWS` in its name: the Linux build of this plugin uses the Windows API, so Vulkan
is loaded from `vulkan-1.dll`, and `VK_USE_PLATFORM_WIN32_KHR` is defined. The same changes are in
the copy of Granite in pj64-parallelrdp.

`volk/`
- `volk.c` is renamed to `volk.cpp`, everything is in the namespace `gliden64_volk`. ANGLE has own
  volk with the same global names.

`util/bitops.hpp`
- The copy in pj64-parallelrdp defines `__GNUC__` by hand. That line is removed, because it breaks
  other headers.

`vulkan/context.hpp`, `context.cpp`
- Enable `VK_EXT_fragment_shader_interlock`, `depthClamp` and `shaderClipDistance`, when supported.

`vulkan/command_buffer.hpp`, `command_buffer.cpp`
- `set_depth_clamp()`.
- Blend constants are a dynamic state. The game changes them all the time, and every value would
  need its own pipeline.
- `set_texture()` with raw views and a layout is public. A read-only depth buffer is sampled with it.

`vulkan/device.cpp`
- The number of samples is a part of the hash of a render pass. Without it a pass with MSAA and the
  same pass without it shared one `VkRenderPass`.

`vulkan/wsi.cpp`
- Prefer 8 bit formats of the swap chain.
- Don't wait in a loop for a surface, while the window is minimized.
