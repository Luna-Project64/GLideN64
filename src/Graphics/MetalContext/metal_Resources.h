#pragma once
#include <array>
#include <memory>
#include <unordered_map>
#include <vector>
#include <Graphics/Context.h>
#include <Graphics/Parameters.h>
#include "metal_Api.h"

namespace metal {

	enum class TextureKind { Color, Depth };

	struct Texture
	{
		Ptr<MTL::Texture> tex;

		TextureKind kind = TextureKind::Color;
		MTL::PixelFormat format = MTL::PixelFormatInvalid;
		u32 bytesPerTexel = 0;
		u32 width = 0;
		u32 height = 0;
		u32 levels = 1;
		u32 samples = 1;
		bool renderTarget = false;
		u32 writes = 0;		// number of draws, clears and blits to this texture

		u64 lastUse = 0;	// number of the last command buffer, which uses the texture
		bool clearPending = false;
		f32 clearValue[4] = {};

		// Texture parameters. Defaults are those of OpenGL.
		u32 minFilter;
		u32 magFilter;
		u32 wrapS;
		u32 wrapT;
		u32 maxLevel = 1000;
		f32 maxAnisotropy = 1.0f;
		MTL::SamplerState * sampler = nullptr;		// owned by the sampler cache

		Texture();
	};

	struct Framebuffer
	{
		u32 color = 0;
		u32 depth = 0;
		// Depth images for N64 Depth Compare
		std::array<u32, 2> images{};
	};

	// Handles of framebuffers and textures never overlap. The core sometimes
	// passes a handle of one kind where the other kind is expected.
	const u32 framebufferHandleBit = 0x40000000;

	class Resources
	{
	public:
		void init();
		void destroy();

		graphics::ObjectHandle createTexture();
		void deleteTexture(graphics::ObjectHandle _name);
		void init2DTexture(const graphics::Context::InitTextureParams & _params);
		void update2DTexture(const graphics::Context::UpdateTextureDataParams & _params);
		void setTextureParameters(const graphics::Context::TexParameters & _params);
		void initRenderbuffer(const graphics::Context::InitRenderbufferParams & _params);

		graphics::ObjectHandle createFramebuffer();
		void deleteFramebuffer(graphics::ObjectHandle _name);

		Texture * texture(u32 _handle) const
		{
			return _handle != 0 && _handle <= m_textures.size() ? m_textures[_handle - 1].get() : nullptr;
		}

		Framebuffer * framebuffer(u32 _handle) const
		{
			if ((_handle & framebufferHandleBit) == 0)
				return nullptr;
			const u32 index = _handle & ~framebufferHandleBit;
			return index < m_framebuffers.size() ? m_framebuffers[index].get() : nullptr;
		}

		// Textures of a framebuffer. Framebuffer 0 is the window. Return nullptr if there is no usable texture.
		Texture * colorOf(u32 _framebuffer);
		Texture * depthOf(u32 _framebuffer) const;

		// The picture, which is shown by presentation.
		Texture & window() { return m_window; }
		// Keeps the picture, if the size is the same.
		void setWindowSize(u32 _width, u32 _height);
		void destroyWindow() { m_window = Texture(); }

		MTL::SamplerState * sampler(Texture & _texture);

		// Has parameters, but no content.
		Texture & defaultTexture() { return m_default; }

		// An empty texture for shaders, which expect one where nothing is bound.
		MTL::Texture * emptyTexture(MTL::TextureType _type, MTL::DataType _dataType);

		void setUnpackAlignment(s32 _alignment) { m_unpackAlignment = _alignment; }
		s32 getUnpackAlignment() const { return m_unpackAlignment; }

		// Uses size, format and number of samples of the texture. Render targets are cleared.
		bool createTextureObject(Texture & _texture, bool _renderTarget);

	private:
		MTL::PixelFormat _uploadFormat(u32 _format, u32 _dataType) const;
		void _upload(Texture & _texture, u32 _level, u32 _x, u32 _y, u32 _width, u32 _height,
			u32 _format, u32 _dataType, const void * _data);

		std::vector<std::unique_ptr<Texture>> m_textures;
		std::vector<u32> m_freeTextures;
		std::vector<std::unique_ptr<Framebuffer>> m_framebuffers;
		std::vector<u32> m_freeFramebuffers;
		Texture m_window;
		Texture m_default;
		std::unordered_map<u64, Ptr<MTL::SamplerState>> m_samplers;
		std::unordered_map<u32, Ptr<MTL::Texture>> m_emptyTextures;
		std::vector<u8> m_convertBuffer;
		s32 m_unpackAlignment = 4;
	};

	// Bytes per texel of the formats, which are used by this backend.
	u32 texelSize(MTL::PixelFormat _format);

	Resources & resources();
}
