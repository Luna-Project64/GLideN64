#include "metal_Device.h"
#include "metal_Program.h"
#include "metal_StateCache.h"

namespace metal {

Program::Program(const VertexShader & _vertexShader, const std::string & _fragmentSource, bool _writesDepth, bool _usesImages)
	: m_vertexShader(_vertexShader)
	, m_writesDepth(_writesDepth)
	, m_usesImages(_usesImages)
{
	const Ptr<MTL::Library> library = device().compile(_fragmentSource);
	m_fragment = Device::function(library, "fragmentMain");
	if (m_writesDepth || m_usesImages)
		m_fragmentPlain = Device::function(library, "fragmentPlain");
}

Program::~Program()
{
	if (state().program() == this)
		state().setProgram(nullptr);
}

const Pipeline & Program::pipeline(const PipelineOptions & _options)
{
	const auto inserted = m_pipelines.try_emplace(_options.key());
	Pipeline & res = inserted.first->second;
	if (!inserted.second)
		return res;

	AutoreleaseScope scope;
	const bool plain = (m_writesDepth && !_options.depth) || (m_usesImages && !_options.images);
	const auto desc = own(MTL::RenderPipelineDescriptor::alloc()->init());
	desc->setVertexFunction(m_vertexShader.function.get());
	desc->setVertexDescriptor(m_vertexShader.layout.get());
	desc->setFragmentFunction((plain ? m_fragmentPlain : m_fragment).get());
	desc->setRasterSampleCount(_options.samples);
	if (_options.depth)
		desc->setDepthAttachmentPixelFormat(MTL::PixelFormatDepth32Float);

	MTL::RenderPipelineColorAttachmentDescriptor * color = desc->colorAttachments()->object(0);
	color->setPixelFormat(_options.colorFormat);
	if (_options.blend) {
		color->setBlendingEnabled(true);
		color->setSourceRGBBlendFactor(_options.blendSrc);
		color->setSourceAlphaBlendFactor(_options.blendSrc);
		color->setDestinationRGBBlendFactor(_options.blendDst);
		color->setDestinationAlphaBlendFactor(_options.blendDst);
	}
	if (_options.images) {
		for (u32 i = 1; i <= 2; ++i) {
			MTL::RenderPipelineColorAttachmentDescriptor * image = desc->colorAttachments()->object(i);
			image->setPixelFormat(MTL::PixelFormatR32Float);
			// Other programs must not touch the images.
			if (!m_usesImages)
				image->setWriteMask(MTL::ColorWriteMaskNone);
		}
	}

	MTL::RenderPipelineReflection * reflection = nullptr;
	res.state = device().createPipeline(desc.get(), &reflection);
	if (!res.state || reflection == nullptr)
		return res;
	const NS::Array * arguments = reflection->fragmentArguments();
	for (NS::UInteger i = 0; i < arguments->count(); ++i) {
		const MTL::Argument * argument = arguments->object<MTL::Argument>(i);
		if (argument->type() != MTL::ArgumentTypeTexture || !argument->active() || argument->index() >= numTextureUnits)
			continue;
		Pipeline::TextureArgument & texture = res.textures[argument->index()];
		texture.used = true;
		texture.type = argument->textureType();
		texture.dataType = argument->textureDataType();
	}
	return res;
}

}
