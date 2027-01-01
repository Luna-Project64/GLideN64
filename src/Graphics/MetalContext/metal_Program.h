#pragma once
#include <array>
#include <string>
#include <unordered_map>
#include <Types.h>
#include "metal_Api.h"

namespace metal {

	const u32 numTextureUnits = 8;
	const u32 numSamplers = 2;
	const u32 numConstantBlocks = 7;		// buffers 0..6 of both stages
	const u32 vertexBufferIndex = 8;

	// Everything, what the GPU wants to know before compilation of a program.
	struct PipelineOptions
	{
		MTL::PixelFormat colorFormat = MTL::PixelFormatInvalid;
		bool images = false;	// depth images for N64 Depth Compare are attached
		bool depth = false;
		u32 samples = 1;
		bool blend = false;
		MTL::BlendFactor blendSrc = MTL::BlendFactorOne;
		MTL::BlendFactor blendDst = MTL::BlendFactorZero;

		u32 key() const
		{
			return u32(colorFormat) | (images ? 1u << 10 : 0) | (depth ? 1u << 11 : 0) | (samples << 12) |
				(blend ? (1u << 18) | (u32(blendSrc) << 19) | (u32(blendDst) << 24) : 0);
		}
	};

	struct Pipeline
	{
		struct TextureArgument
		{
			bool used = false;
			MTL::TextureType type = MTL::TextureType2D;
			MTL::DataType dataType = MTL::DataTypeFloat;
		};

		Ptr<MTL::RenderPipelineState> state;	// null, if creation failed
		std::array<TextureArgument, numTextureUnits> textures;
	};

	struct VertexShader
	{
		Ptr<MTL::Function> function;
		Ptr<MTL::VertexDescriptor> layout;
	};

	// Shaders of one program and pipelines, which are made of them.
	class Program
	{
	public:
		// The source has function fragmentMain. If that one writes depth or depth images, there is also
		// function fragmentPlain, which writes only color. It is used when there is nothing else to write to.
		Program(const VertexShader & _vertexShader, const std::string & _fragmentSource, bool _writesDepth, bool _usesImages);
		~Program();
		Program(const Program &) = delete;
		Program & operator=(const Program &) = delete;

		bool isValid() const { return m_vertexShader.function && m_fragment; }
		const Pipeline & pipeline(const PipelineOptions & _options);

	private:
		VertexShader m_vertexShader;
		Ptr<MTL::Function> m_fragment;
		Ptr<MTL::Function> m_fragmentPlain;
		bool m_writesDepth;
		bool m_usesImages;
		std::unordered_map<u32, Pipeline> m_pipelines;
	};
}
