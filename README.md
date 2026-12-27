GLideN64
========

A new generation, open-source graphics plugin for N64 emulators.

Find WIP builds [here](https://github.com/gonetz/GLideN64/issues/1574). WIP
builds have the latest features and fixes, and are generally stable, but may
introduce bugs and have incomplete translations.

Continuous integration build history:
* for mupen64plus for Windows:
https://ci.appveyor.com/project/gonetz/gliden64/history
* for mupen64plus for Linux and MacOsX:
https://travis-ci.org/gonetz/GLideN64/builds

To get CI builds for mupen64plus for Windows: open build history, select build, click to ARTIFACTS:
you will get link to mupen64plus-video-GLideN64.dll

Windows build status for master branch:
[![Build status](https://ci.appveyor.com/api/projects/status/vx18fie77cgq23i8/branch/master?svg=true)](https://ci.appveyor.com/project/gonetz/gliden64/branch/master)

Linux and MacOsX build status for master branch:
[![Build Status](https://travis-ci.org/gonetz/GLideN64.svg?branch=master)](https://travis-ci.org/gonetz/GLideN64)

Vulkan renderer
---------------
The Zilmar version of the plugin (Project64) has a Vulkan renderer, which works without ANGLE. It
is experimental and never the default. Select "Vulkan native" in the settings, or set `angle\renderer`
to 4 in `GLideN64.ini`. It was tested on Linux with an NVIDIA GPU only.

It needs Vulkan 1.1. N64 depth compare also needs `VK_EXT_fragment_shader_interlock`. When Vulkan can't
be started, OpenGL is used and the reason is written to `gliden64.log`.

The source code is in `src/Graphics/VulkanContext`. glslang is a submodule, so get it before the build:

    git submodule update --init

Third-party code of this renderer. The licences are in the `licenses` folder:
* [Granite](https://github.com/Themaister/Granite), with volk: MIT
* [glslang](https://github.com/KhronosGroup/glslang): 3-clause BSD, MIT and others, see its licence
* [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross): used under MIT
* [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers): Apache-2.0
