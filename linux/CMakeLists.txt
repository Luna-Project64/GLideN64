cmake_minimum_required(VERSION 3.24)

set(CMAKE_C_COMPILER "clang" CACHE STRING "C compiler" FORCE)
set(CMAKE_CXX_COMPILER "clang++" CACHE STRING "C++ compiler" FORCE)
project(GLideN64 LANGUAGES C CXX)

set(DOWS "${CMAKE_SOURCE_DIR}/dows-release" CACHE PATH "SDK of dows")
include(${DOWS}/cmake/dows.cmake)
set(CMAKE_CXX_STANDARD 20)

# Root of the GLideN64 source tree (one level up from linux/).
get_filename_component(SRC_ROOT ${CMAKE_SOURCE_DIR}/.. ABSOLUTE)
set(SRC_DIR ${SRC_ROOT}/src)

# ---------------------------------------------------------------------------
# Generated Revision.h (normally produced by src/getRevision.sh)
# ---------------------------------------------------------------------------
set(REVISION_HEADER ${SRC_DIR}/Revision.h)
execute_process(
    COMMAND git -C ${SRC_ROOT} rev-parse --short HEAD
    OUTPUT_VARIABLE GLIDEN64_REVISION
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(NOT GLIDEN64_REVISION)
    set(GLIDEN64_REVISION unknown)
endif()

file(CONFIGURE OUTPUT ${REVISION_HEADER} NEWLINE_STYLE UNIX @ONLY CONTENT
    "#define PLUGIN_REVISION ${GLIDEN64_REVISION}\n#define PLUGIN_REVISION_W L${GLIDEN64_REVISION}\n")
message(STATUS "GLideN64 revision: ${GLIDEN64_REVISION}")

add_library(GLideN64 SHARED
    # core
    ${SRC_DIR}/BufferCopy/ColorBufferToRDRAM.cpp
    ${SRC_DIR}/BufferCopy/DepthBufferToRDRAM.cpp
    ${SRC_DIR}/BufferCopy/RDRAMtoColorBuffer.cpp
    ${SRC_DIR}/Combiner.cpp
    ${SRC_DIR}/CombinerKey.cpp
    ${SRC_DIR}/CommonPluginAPI.cpp
    ${SRC_DIR}/common/CommonAPIImpl_common.cpp
    ${SRC_DIR}/common/QueueExecutor.cpp
    ${SRC_DIR}/Config.cpp
    ${SRC_DIR}/convert.cpp
    ${SRC_DIR}/CRC_OPT.cpp
    ${SRC_DIR}/DebugDump.cpp
    ${SRC_DIR}/Debugger.cpp
    ${SRC_DIR}/DepthBuffer.cpp
    ${SRC_DIR}/DepthBufferRender/ClipPolygon.cpp
    ${SRC_DIR}/DepthBufferRender/DepthBufferRender.cpp
    ${SRC_DIR}/DisplayLoadProgress.cpp
    ${SRC_DIR}/DisplayWindow.cpp
    ${SRC_DIR}/FrameBuffer.cpp
    ${SRC_DIR}/FrameBufferInfo.cpp
    ${SRC_DIR}/GBI.cpp
    ${SRC_DIR}/gDP.cpp
    ${SRC_DIR}/GLideN64.cpp
    ${SRC_DIR}/Graphics/ColorBufferReader.cpp
    ${SRC_DIR}/Graphics/CombinerProgram.cpp
    ${SRC_DIR}/Graphics/Context.cpp
    ${SRC_DIR}/Graphics/ObjectHandle.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/GLFunctions.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/GLSL/glsl_CombinerInputs.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/GLSL/glsl_CombinerProgramBuilder.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/GLSL/glsl_CombinerProgramImpl.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/GLSL/glsl_CombinerProgramUniformFactory.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/GLSL/glsl_FXAA.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/GLSL/glsl_ShaderStorage.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/GLSL/glsl_SpecialShadersFactory.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/GLSL/glsl_Utils.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_Attributes.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_BufferedDrawer.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_BufferManipulationObjectFactory.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_CachedFunctions.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_ColorBufferReaderWithBufferStorage.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_ColorBufferReaderWithEGLImage.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_ColorBufferReaderWithPixelBuffer.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_ColorBufferReaderWithReadPixels.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_ContextImpl.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_GLInfo.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_Parameters.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_TextureManipulationObjectFactory.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_UnbufferedDrawer.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/opengl_Utils.cpp
    ${SRC_DIR}/gSP.cpp
    ${SRC_DIR}/iob.cpp
    ${SRC_DIR}/Keys.cpp
    ${SRC_DIR}/Log.cpp
    ${SRC_DIR}/N64.cpp
    ${SRC_DIR}/NoiseTexture.cpp
    ${SRC_DIR}/PaletteTexture.cpp
    ${SRC_DIR}/Performance.cpp
    ${SRC_DIR}/PostProcessor.cpp
    ${SRC_DIR}/RDP.cpp
    ${SRC_DIR}/GraphicsDrawer.cpp
    ${SRC_DIR}/RSP.cpp
    ${SRC_DIR}/RSP_LoadMatrix.cpp
    ${SRC_DIR}/SoftwareRender.cpp
    ${SRC_DIR}/TexrectDrawer.cpp
    ${SRC_DIR}/TextDrawer.cpp
    ${SRC_DIR}/TextureFilterHandler.cpp
    ${SRC_DIR}/Textures.cpp
    ${SRC_DIR}/VI.cpp
    ${SRC_DIR}/ZlutTexture.cpp

    # uCodes
    ${SRC_DIR}/uCodes/F3D.cpp
    ${SRC_DIR}/uCodes/F3DAM.cpp
    ${SRC_DIR}/uCodes/F3DBETA.cpp
    ${SRC_DIR}/uCodes/F3DDKR.cpp
    ${SRC_DIR}/uCodes/F3DEX.cpp
    ${SRC_DIR}/uCodes/F3DEX2.cpp
    ${SRC_DIR}/uCodes/F3DEX2ACCLAIM.cpp
    ${SRC_DIR}/uCodes/F3DEX2CBFD.cpp
    ${SRC_DIR}/uCodes/F3DEX3.cpp
    ${SRC_DIR}/uCodes/F3DZEX2.cpp
    ${SRC_DIR}/uCodes/F3DFLX2.cpp
    ${SRC_DIR}/uCodes/F3DGOLDEN.cpp
    ${SRC_DIR}/uCodes/F3DPD.cpp
    ${SRC_DIR}/uCodes/F3DSETA.cpp
    ${SRC_DIR}/uCodes/F3DTEXA.cpp
    ${SRC_DIR}/uCodes/F5Indi_Naboo.cpp
    ${SRC_DIR}/uCodes/F5Rogue.cpp
    ${SRC_DIR}/uCodes/L3D.cpp
    ${SRC_DIR}/uCodes/L3DEX.cpp
    ${SRC_DIR}/uCodes/L3DEX2.cpp
    ${SRC_DIR}/uCodes/S2DEX.cpp
    ${SRC_DIR}/uCodes/S2DEX2.cpp
    ${SRC_DIR}/uCodes/T3DUX.cpp
    ${SRC_DIR}/uCodes/Turbo3D.cpp
    ${SRC_DIR}/uCodes/ZSort.cpp
    ${SRC_DIR}/uCodes/ZSortBOSS.cpp

    # Windows (Zilmar / Project64 flavor, as in GLideN64.vcxproj Debug|Release)
    ${SRC_DIR}/windows/CommonAPIImpl_windows.cpp
    ${SRC_DIR}/windows/Config_windows.cpp
    ${SRC_DIR}/windows/GLideN64_windows.cpp
    ${SRC_DIR}/windows/MemoryStatus_windows.cpp
    ${SRC_DIR}/windows/ScreenShot.cpp
    ${SRC_DIR}/windows/ZilmarAPIImpl_windows.cpp
    ${SRC_DIR}/Graphics/OpenGLContext/windows/windows_DisplayWindow.cpp
    ${SRC_DIR}/ZilmarPluginAPI.cpp

    # GLideNHQ texture filter library (statically linked, cf. libGLideNHQ.vcxproj)
    ${SRC_DIR}/GLideNHQ/TextureFilters.cpp
    ${SRC_DIR}/GLideNHQ/TextureFilters_2xsai.cpp
    ${SRC_DIR}/GLideNHQ/TextureFilters_hq2x.cpp
    ${SRC_DIR}/GLideNHQ/TextureFilters_hq4x.cpp
    ${SRC_DIR}/GLideNHQ/TextureFilters_xbrz.cpp
    ${SRC_DIR}/GLideNHQ/TxCache.cpp
    ${SRC_DIR}/GLideNHQ/TxDbg.cpp
    ${SRC_DIR}/GLideNHQ/TxFilter.cpp
    ${SRC_DIR}/GLideNHQ/TxFilterExport.cpp
    ${SRC_DIR}/GLideNHQ/TxHiResCache.cpp
    ${SRC_DIR}/GLideNHQ/TxHiResLoader.cpp
    ${SRC_DIR}/GLideNHQ/TxHiResNoCache.cpp
    ${SRC_DIR}/GLideNHQ/TxImage.cpp
    ${SRC_DIR}/GLideNHQ/TxQuantize.cpp
    ${SRC_DIR}/GLideNHQ/TxReSample.cpp
    ${SRC_DIR}/GLideNHQ/TxTexCache.cpp
    ${SRC_DIR}/GLideNHQ/TxUtil.cpp

    # osal (cf. osal.vcxproj)
    ${SRC_DIR}/osal/osal_files_unix.c
    ${SRC_DIR}/osal/osal_keys_unix.c

    ${SRC_DIR}/GLideNUI-wtl/About.cpp
    ${SRC_DIR}/GLideNUI-wtl/config-angle.cpp
    ${SRC_DIR}/GLideNUI-wtl/config-debug.cpp
    ${SRC_DIR}/GLideNUI-wtl/config-emulation.cpp
    ${SRC_DIR}/GLideNUI-wtl/config-framebuffer.cpp
    ${SRC_DIR}/GLideNUI-wtl/config-osd.cpp
    ${SRC_DIR}/GLideNUI-wtl/config-overscan.cpp
    ${SRC_DIR}/GLideNUI-wtl/config-tab.cpp
    ${SRC_DIR}/GLideNUI-wtl/config-texture.cpp
    ${SRC_DIR}/GLideNUI-wtl/config-video.cpp
    ${SRC_DIR}/GLideNUI-wtl/ConfigDlg.cpp
    ${SRC_DIR}/GLideNUI-wtl/FileClass.cpp
    ${SRC_DIR}/GLideNUI-wtl/FontInfo.cpp
    ${SRC_DIR}/GLideNUI-wtl/fullscreenresolutions_windows.cpp
    ${SRC_DIR}/GLideNUI-wtl/GLideNUI.cpp
    ${SRC_DIR}/GLideNUI-wtl/GlSettings.cpp
    ${SRC_DIR}/GLideNUI-wtl/IniFileClass.cpp
    ${SRC_DIR}/GLideNUI-wtl/InputDialog.cpp
    ${SRC_DIR}/GLideNUI-wtl/Language.cpp
    ${SRC_DIR}/GLideNUI-wtl/Settings.cpp
    ${SRC_DIR}/GLideNUI-wtl/UIConfig.cpp
    ${SRC_DIR}/GLideNUI-wtl/util/StdString.cpp
    ${SRC_DIR}/GLideNUI-wtl/util/util.cpp
    ${SRC_DIR}/GLideNUI-wtl/wtl-BitmapPicture.cpp
    ${SRC_DIR}/GLideNUI-wtl/wtl-ColorButton.cpp
    ${SRC_DIR}/GLideNUI-wtl/wtl-OsdButton.cpp
    ${SRC_DIR}/GLideNUI-wtl/wtl-OsdPreview.cpp
    ${SRC_DIR}/GLideNUI-wtl/util/md5.cpp
    ${SRC_DIR}/GLideNUI-wtl/util/path.cpp
    ${SRC_DIR}/GLideNUI-wtl/util/StdString.cpp
    ${SRC_DIR}/GLideNUI-wtl/util/util.cpp
)

target_compile_options(GLideN64 PRIVATE
    -include ${CMAKE_SOURCE_DIR}/portability.h
    -Wall -Wextra
    -Wno-missing-field-initializers
    -Wno-empty-body
    -Wno-unused-parameter
    -ffast-math
)
target_compile_definitions(GLideN64 PRIVATE
    WIN64 UNICODE _UNICODE _USRDLL NOMINMAX
    OS_WINDOWS __MSC__
    TXFILTER_LIB WTL_UI
)
target_include_directories(GLideN64 PRIVATE
    ${SRC_DIR}
    ${SRC_DIR}/inc
    ${SRC_DIR}/inc/freetype/include
    ${SRC_DIR}/osal
    ${SRC_DIR}/GLideNHQ
    ${SRC_DIR}/GLideNUI-wtl/WTL
)

find_package(OpenGL REQUIRED)
find_package(PNG REQUIRED)
target_include_directories(GLideN64 PRIVATE ${PNG_INCLUDE_DIRS})
if(APPLE)
    target_sources(GLideN64 PRIVATE
        ${SRC_DIR}/Graphics/NativeCommon/native_Constants.cpp
        ${SRC_DIR}/Graphics/NativeCommon/native_UniformFactory.cpp
        ${SRC_DIR}/Graphics/MetalContext/metal_Api.cpp
        ${SRC_DIR}/Graphics/MetalContext/metal_Blit.cpp
        ${SRC_DIR}/Graphics/MetalContext/metal_Commands.cpp
        ${SRC_DIR}/Graphics/MetalContext/metal_ContextImpl.cpp
        ${SRC_DIR}/Graphics/MetalContext/metal_Device.cpp
        ${SRC_DIR}/Graphics/MetalContext/metal_DisplayWindow.cpp
        ${SRC_DIR}/Graphics/MetalContext/metal_Drawer.cpp
        ${SRC_DIR}/Graphics/MetalContext/metal_Program.cpp
        ${SRC_DIR}/Graphics/MetalContext/metal_Readback.cpp
        ${SRC_DIR}/Graphics/MetalContext/metal_Resources.cpp
        ${SRC_DIR}/Graphics/MetalContext/metal_StateCache.cpp
        ${SRC_DIR}/Graphics/MetalContext/msl_CombinerProgramBuilder.cpp
        ${SRC_DIR}/Graphics/MetalContext/msl_CombinerProgramImpl.cpp
        ${SRC_DIR}/Graphics/MetalContext/msl_Common.cpp
        ${SRC_DIR}/Graphics/MetalContext/msl_SpecialShaders.cpp
    )
    target_include_directories(GLideN64 SYSTEM PRIVATE ${SRC_DIR}/inc/metal-cpp)
    target_link_libraries(GLideN64 PRIVATE z "-framework Metal" "-framework QuartzCore" "-framework Foundation")
endif()
target_link_libraries(GLideN64 PRIVATE
    dows::dows dows::gdi32 dows::user32 dows::win32u dows::comctl32 dows::combase
    dows::coml2 dows::imm32 dows::uxtheme dows::opengl32 dows::atl dows::freetype
    pthread dl m
)

dows_target(GLideN64 FSRM SYM gliden64.sym RC ${SRC_DIR}/GLideNUI-wtl/GLideNUI.rc)
