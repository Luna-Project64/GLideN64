#include <algorithm>
#include <Graphics/Parameters.h>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include <Config.h>
#include <Log.h>
#include "metal_Blit.h"
#include "metal_ContextImpl.h"
#include "metal_Device.h"
#include "metal_Drawer.h"
#include "metal_Readback.h"
#include "metal_Resources.h"
#include "metal_StateCache.h"
#include "msl_CombinerProgramBuilder.h"
#include "msl_SpecialShaders.h"

using namespace graphics;

namespace metal {

// The core describes formats with constants of OpenGL. class Resources converts them to formats of Metal.
struct FramebufferTextureFormatsMetal : public FramebufferTextureFormats
{
	FramebufferTextureFormatsMetal()
	{
		init();
	}

protected:
	void init() override
	{
		monochromeInternalFormat = InternalColorFormatParam(GL_R8);
		monochromeFormat = ColorFormatParam(GL_RED);
		monochromeType = DatatypeParam(GL_UNSIGNED_BYTE);
		monochromeFormatBytes = 1;

		colorInternalFormat = InternalColorFormatParam(GL_RGBA8);
		colorFormat = ColorFormatParam(GL_RGBA);
		colorType = DatatypeParam(GL_UNSIGNED_BYTE);
		colorFormatBytes = 4;

		depthInternalFormat = InternalColorFormatParam(GL_DEPTH_COMPONENT32F);
		depthFormat = ColorFormatParam(GL_DEPTH_COMPONENT);
		depthType = DatatypeParam(GL_FLOAT);
		depthFormatBytes = 4;

		depthImageInternalFormat = InternalColorFormatParam(GL_R32F);
		depthImageFormat = ColorFormatParam(GL_RED);
		depthImageType = DatatypeParam(GL_FLOAT);
		depthImageFormatBytes = 4;

		lutInternalFormat = InternalColorFormatParam(GL_R32UI);
		lutFormat = ColorFormatParam(GL_RED_INTEGER);
		lutType = DatatypeParam(GL_UNSIGNED_INT);
		lutFormatBytes = 4;

		noiseInternalFormat = InternalColorFormatParam(GL_R8);
		noiseFormat = ColorFormatParam(GL_RED);
		noiseType = DatatypeParam(GL_UNSIGNED_BYTE);
		noiseFormatBytes = 1;
	}
};

ContextImpl::ContextImpl()
{
}

ContextImpl::~ContextImpl()
{
	destroy();
}

void ContextImpl::init()
{
	state().init();
	resources().init();
	native::constants() = native::Constants();
	if (device().isCreated()) {
		if (!blitter().init())
			LOG(LOG_ERROR, "Metal: initialization failed\n");
	} else {
		// The core does not check for errors and calls the context anyway.
		// Without the device all objects are empty and nothing is drawn.
		LOG(LOG_ERROR, "Metal: there is no device, nothing will be drawn\n");
	}
	config.texture.maxAnisotropyF = static_cast<f32>(std::min(config.texture.maxAnisotropy, 16u));
	m_initialized = true;
	resetCombinerProgramBuilder();
}

void ContextImpl::destroy()
{
	if (!m_initialized)
		return;
	m_initialized = false;
	m_specialShadersFactory.reset();
	m_combinerProgramBuilder.reset();
	blitter().destroy();
	resources().destroy();
	state().destroy();
}

void ContextImpl::setClampMode(ClampMode _mode)
{
	state().setClampMode(_mode);
}

ClampMode ContextImpl::getClampMode()
{
	return state().getClampMode();
}

void ContextImpl::enable(EnableParam _parameter, bool _enable)
{
	state().enable(u32(_parameter), _enable);
}

u32 ContextImpl::isEnabled(EnableParam _parameter)
{
	return state().isEnabled(u32(_parameter)) ? 1 : 0;
}

void ContextImpl::cullFace(CullModeParam _mode)
{
	state().setCullFace(u32(_mode));
}

void ContextImpl::enableDepthWrite(bool _enable)
{
	state().setDepthWrite(_enable);
}

void ContextImpl::setDepthCompare(CompareParam _mode)
{
	state().setDepthCompare(u32(_mode));
}

void ContextImpl::setViewport(s32 _x, s32 _y, s32 _width, s32 _height)
{
	state().setViewport(_x, _y, _width, _height);
}

void ContextImpl::setScissor(s32 _x, s32 _y, s32 _width, s32 _height)
{
	state().setScissor(_x, _y, _width, _height);
}

void ContextImpl::setBlending(BlendParam _sfactor, BlendParam _dfactor)
{
	state().setBlending(u32(_sfactor), u32(_dfactor));
}

void ContextImpl::setBlendColor(f32, f32, f32, f32 _alpha)
{
	// Only alpha of the blend color is used by the core.
	state().setBlendColor(_alpha);
}

void ContextImpl::clearColorBuffer(f32 _red, f32 _green, f32 _blue, f32 _alpha)
{
	const f32 color[4] = { _red, _green, _blue, _alpha };
	state().clearColor(color);
}

void ContextImpl::clearDepthBuffer()
{
	state().clearDepth();
}

void ContextImpl::setPolygonOffset(f32 _factor, f32 _units)
{
	state().setPolygonOffset(_factor, _units);
}

/*---------------Texture-------------*/

ObjectHandle ContextImpl::createTexture(Parameter)
{
	return resources().createTexture();
}

void ContextImpl::deleteTexture(ObjectHandle _name)
{
	resources().deleteTexture(_name);
}

void ContextImpl::init2DTexture(const Context::InitTextureParams & _params)
{
	resources().init2DTexture(_params);
}

void ContextImpl::update2DTexture(const Context::UpdateTextureDataParams & _params)
{
	resources().update2DTexture(_params);
}

void ContextImpl::setTextureParameters(const Context::TexParameters & _parameters)
{
	state().bindTexture(u32(_parameters.textureUnitIndex), u32(_parameters.handle));
	resources().setTextureParameters(_parameters);
}

void ContextImpl::bindTexture(const Context::BindTextureParameters & _params)
{
	state().bindTexture(u32(_params.textureUnitIndex), u32(_params.texture));
}

void ContextImpl::setTextureUnpackAlignment(s32 _param)
{
	resources().setUnpackAlignment(_param);
}

s32 ContextImpl::getTextureUnpackAlignment() const
{
	return resources().getUnpackAlignment();
}

s32 ContextImpl::getMaxTextureSize() const
{
	return 16384;
}

void ContextImpl::bindImageTexture(const Context::BindImageTextureParameters &)
{
	// Depth images are attachments of framebuffers.
}

u32 ContextImpl::convertInternalTextureFormat(u32 _format) const
{
	return _format;
}

void ContextImpl::textureBarrier()
{
}

u32 ContextImpl::getFramebufferWriteCount(ObjectHandle _framebuffer, bool _depth) const
{
	const Framebuffer * fbo = resources().framebuffer(u32(_framebuffer));
	if (fbo == nullptr)
		return 0;
	const Texture * texture = resources().texture(_depth ? fbo->depth : fbo->color);
	return texture != nullptr ? texture->writes : 0;
}

/*---------------Framebuffer-------------*/

FramebufferTextureFormats * ContextImpl::getFramebufferTextureFormats()
{
	return new FramebufferTextureFormatsMetal;
}

ObjectHandle ContextImpl::createFramebuffer()
{
	return resources().createFramebuffer();
}

void ContextImpl::deleteFramebuffer(ObjectHandle _name)
{
	resources().deleteFramebuffer(_name);
}

void ContextImpl::bindFramebuffer(BufferTargetParam _target, ObjectHandle _name)
{
	state().bindFramebuffer(u32(_target), u32(_name));
}

ObjectHandle ContextImpl::createRenderbuffer()
{
	return resources().createTexture();
}

void ContextImpl::initRenderbuffer(const Context::InitRenderbufferParams & _params)
{
	resources().initRenderbuffer(_params);
}

void ContextImpl::addFrameBufferRenderTarget(const Context::FrameBufferRenderTarget & _params)
{
	state().bindFramebuffer(u32(_params.bufferTarget), u32(_params.bufferHandle));
	Framebuffer * fbo = resources().framebuffer(u32(_params.bufferHandle));
	if (fbo == nullptr)
		return;
	if (u32(_params.attachment) == GL_COLOR_ATTACHMENT0)
		fbo->color = u32(_params.textureHandle);
	else if (u32(_params.attachment) == GL_COLOR_ATTACHMENT1)
		fbo->images[0] = u32(_params.textureHandle);
	else if (u32(_params.attachment) == GL_COLOR_ATTACHMENT2)
		fbo->images[1] = u32(_params.textureHandle);
	else if (u32(_params.attachment) == GL_DEPTH_ATTACHMENT)
		fbo->depth = u32(_params.textureHandle);
}

bool ContextImpl::blitFramebuffers(const Context::BlitFramebuffersParams & _params)
{
	return blitter().blit(_params);
}

void ContextImpl::setDrawBuffers(u32)
{
	// Programs know which targets they write to.
}

/*---------------Pixelbuffer-------------*/

graphics::PixelReadBuffer * ContextImpl::createPixelReadBuffer(size_t _sizeInBytes)
{
	return new PixelReadBuffer(_sizeInBytes);
}

graphics::ColorBufferReader * ContextImpl::createColorBufferReader(CachedTexture * _pTexture)
{
	return new ColorBufferReader(_pTexture);
}

/*---------------Shaders-------------*/

bool ContextImpl::isCombinerProgramBuilderObsolete()
{
	return !m_combinerProgramBuilder || m_combinerProgramBuilder->isObsolete();
}

void ContextImpl::resetCombinerProgramBuilder()
{
	if (!isCombinerProgramBuilderObsolete())
		return;
	m_combinerProgramBuilder.reset(new msl::CombinerProgramBuilder);
	m_specialShadersFactory.reset(new msl::SpecialShadersFactory);
}

CombinerProgram * ContextImpl::createCombinerProgram(Combiner & _color, Combiner & _alpha, const CombinerKey & _key)
{
	return m_combinerProgramBuilder->buildCombinerProgram(_color, _alpha, _key);
}

// macOS has its own cache of compiled shaders.
bool ContextImpl::saveShadersStorage(const Combiners &)
{
	return false;
}

bool ContextImpl::loadShadersStorage(Combiners &)
{
	return false;
}

ShaderProgram * ContextImpl::createDepthFogShader()
{
	return m_specialShadersFactory->createShadowMapShader();
}

TexrectDrawerShaderProgram * ContextImpl::createTexrectDrawerDrawShader()
{
	return m_specialShadersFactory->createTexrectDrawerDrawShader();
}

ShaderProgram * ContextImpl::createTexrectDrawerClearShader()
{
	return m_specialShadersFactory->createTexrectDrawerClearShader();
}

ShaderProgram * ContextImpl::createTexrectCopyShader()
{
	return m_specialShadersFactory->createTexrectCopyShader();
}

ShaderProgram * ContextImpl::createGammaCorrectionShader()
{
	return m_specialShadersFactory->createGammaCorrectionShader();
}

ShaderProgram * ContextImpl::createOrientationCorrectionShader()
{
	return m_specialShadersFactory->createOrientationCorrectionShader();
}

ShaderProgram * ContextImpl::createFXAAShader()
{
	return m_specialShadersFactory->createFXAAShader();
}

TextDrawerShaderProgram * ContextImpl::createTextDrawerShader()
{
	return m_specialShadersFactory->createTextDrawerShader();
}

void ContextImpl::resetShaderProgram()
{
	state().setProgram(nullptr);
}

void ContextImpl::drawTriangles(const Context::DrawTriangleParameters & _params)
{
	metal::drawTriangles(_params);
}

void ContextImpl::drawRects(const Context::DrawRectParameters & _params)
{
	metal::drawRects(_params);
}

void ContextImpl::drawLine(f32, SPVertex * _vertices)
{
	metal::drawLine(_vertices);
}

f32 ContextImpl::getMaxLineWidth()
{
	return 1.0f;
}

bool ContextImpl::isSupported(SpecialFeatures _feature) const
{
	switch (_feature) {
	case SpecialFeatures::Multisampling:
	case SpecialFeatures::BlitFramebuffer:
	case SpecialFeatures::DepthFramebufferTextures:
	case SpecialFeatures::IntegerTextures:
	case SpecialFeatures::ClipControl:
	case SpecialFeatures::FramebufferFetch:
		return true;
	case SpecialFeatures::WeakBlitFramebuffer:
	case SpecialFeatures::ShaderProgramBinary:
	case SpecialFeatures::ImageTextures:
	case SpecialFeatures::TextureBarrier:
		return false;
	}
	return false;
}

bool ContextImpl::isError() const
{
	return false;
}

bool ContextImpl::isFramebufferError() const
{
	return false;
}

}
