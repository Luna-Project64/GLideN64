#include <algorithm>
#include <Log.h>
#include "metal_Commands.h"
#include "metal_Device.h"
#include "metal_Resources.h"

namespace metal {

Device & device()
{
	static Device * instance = new Device;
	return *instance;
}

// Row 0 of our textures is the bottom one, so the picture is turned here.
static const char * presentShader =
	"#include <metal_stdlib>\n"
	"using namespace metal;\n"
	"vertex float4 presentVertex(uint id [[vertex_id]]) {\n"
	"  return float4(id == 1 ? 3.0 : -1.0, id == 2 ? 3.0 : -1.0, 0.0, 1.0);\n"
	"}\n"
	"fragment float4 presentFragment(float4 position [[position]], texture2d<float> picture [[texture(0)]]) {\n"
	"  uint2 size = uint2(picture.get_width(), picture.get_height());\n"
	"  uint2 coord = min(uint2(position.xy), size - 1);\n"
	"  return float4(picture.read(uint2(coord.x, size.y - 1 - coord.y)).rgb, 1.0);\n"
	"}\n";

bool Device::create(HWND _hWnd, u32 _width, u32 _height, bool _vsync)
{
	AutoreleaseScope scope;
	destroy();
	m_hWnd = _hWnd;
	void * layer = nullptr;
	m_surface = dows_metal_surface_create(_hWnd, &layer);
	if (m_surface == nullptr || layer == nullptr) {
		LOG(LOG_ERROR, "Metal: the window has no Metal layer\n");
		destroy();
		return false;
	}
	m_layer = keep(static_cast<CA::MetalLayer *>(layer));
	m_device = keep(m_layer->device());
	if (!m_device) {
		LOG(LOG_ERROR, "Metal: the layer has no device\n");
		destroy();
		return false;
	}
	// The layer may have been used by another plugin, so nothing is left at its default.
	m_layer->setPixelFormat(MTL::PixelFormatBGRA8Unorm);
	m_layer->setFramebufferOnly(true);
	setMaximumDrawableCount(m_layer.get(), 3);
	setDisplaySync(m_layer.get(), _vsync);
	setOpaque(m_layer.get());
	resize(_width, _height);

	m_queue = own(m_device->newCommandQueue());
	if (m_queue) {
		if (const Ptr<MTL::Library> library = compile(presentShader)) {
			const Ptr<MTL::Function> vertex = function(library, "presentVertex");
			const Ptr<MTL::Function> fragment = function(library, "presentFragment");
			const auto desc = own(MTL::RenderPipelineDescriptor::alloc()->init());
			desc->setVertexFunction(vertex.get());
			desc->setFragmentFunction(fragment.get());
			desc->colorAttachments()->object(0)->setPixelFormat(MTL::PixelFormatBGRA8Unorm);
			m_presentPipeline = createPipeline(desc.get());
		}
	}
	if (!m_presentPipeline) {
		LOG(LOG_ERROR, "Metal: initialization of the device failed\n");
		destroy();
		return false;
	}
	LOG(LOG_MINIMAL, "Metal: %s\n", m_device->name()->utf8String());
	return true;
}

void Device::destroy()
{
	AutoreleaseScope scope;
	commands().destroy();
	m_presentPipeline.reset();
	m_queue.reset();
	m_layer.reset();
	m_device.reset();
	if (m_surface != nullptr)
		dows_metal_surface_destroy(m_surface);
	m_surface = nullptr;
	m_hWnd = nullptr;
}

void Device::resize(u32 _width, u32 _height)
{
	if (!m_layer)
		return;
	CGSize size;
	size.width = std::max(_width, 1u);
	size.height = std::max(_height, 1u);
	const CGSize old = m_layer->drawableSize();
	if (old.width != size.width || old.height != size.height)
		m_layer->setDrawableSize(size);
}

void Device::present(Texture & _picture)
{
	AutoreleaseScope scope;
	Commands & cmds = commands();
	// There is nothing to draw to in a minimized window, and waiting for that takes a second.
	CA::MetalDrawable * drawable = nullptr;
	if (_picture.tex && !IsIconic(GetAncestor(m_hWnd, GA_ROOT))) {
		cmds.flushClear(_picture);
		cmds.endPass();
		drawable = m_layer->nextDrawable();
	}
	if (drawable == nullptr) {
		cmds.submit();
		cmds.frameEnded();
		return;
	}

	const auto desc = own(MTL::RenderPassDescriptor::alloc()->init());
	MTL::RenderPassColorAttachmentDescriptor * color = desc->colorAttachments()->object(0);
	color->setTexture(drawable->texture());
	color->setLoadAction(MTL::LoadActionDontCare);
	color->setStoreAction(MTL::StoreActionStore);
	MTL::CommandBuffer * cmd = cmds.cmd();
	MTL::RenderCommandEncoder * encoder = cmd->renderCommandEncoder(desc.get());
	encoder->setRenderPipelineState(m_presentPipeline.get());
	encoder->setFragmentTexture(_picture.tex.get(), 0);
	encoder->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0), NS::UInteger(3));
	encoder->endEncoding();
	cmds.used(_picture);

	dows_metal_surface_update(m_surface);
	cmd->presentDrawable(drawable);
	cmds.submit();
	dows_metal_surface_present(m_surface);
	cmds.frameEnded();
}

Ptr<MTL::Library> Device::compile(const std::string & _source) const
{
	if (!m_device)
		return {};
	AutoreleaseScope scope;
	const auto options = own(MTL::CompileOptions::alloc()->init());
	// The newest version on macOS 12.
	options->setLanguageVersion(MTL::LanguageVersion2_4);
	// Its replacement needs macOS 15.
	options->setFastMathEnabled(true);
	NS::Error * error = nullptr;
	Ptr<MTL::Library> library = own(m_device->newLibrary(string(_source.c_str()), options.get(), &error));
	if (!library)
		LOG(LOG_ERROR, "Metal: shader compilation failed: %s\n%s\n", errorText(error), _source.c_str());
	return library;
}

Ptr<MTL::Function> Device::function(const Ptr<MTL::Library> & _library, const char * _name)
{
	AutoreleaseScope scope;
	return _library ? own(_library->newFunction(string(_name))) : Ptr<MTL::Function>();
}

Ptr<MTL::RenderPipelineState> Device::createPipeline(const MTL::RenderPipelineDescriptor * _desc,
	MTL::RenderPipelineReflection ** _reflection) const
{
	NS::Error * error = nullptr;
	Ptr<MTL::RenderPipelineState> pipeline;
	if (_reflection != nullptr)
		pipeline = own(m_device->newRenderPipelineState(_desc, MTL::PipelineOptionArgumentInfo, _reflection, &error));
	else
		pipeline = own(m_device->newRenderPipelineState(_desc, &error));
	if (!pipeline)
		LOG(LOG_ERROR, "Metal: creation of a pipeline failed: %s\n", errorText(error));
	return pipeline;
}

u32 Device::supportedSamples(u32 _requested) const
{
	for (u32 samples = std::min(_requested, 32u); samples > 1; --samples) {
		if (m_device && m_device->supportsTextureSampleCount(samples))
			return samples;
	}
	return 1;
}

}
