#pragma once
#include <memory>
#include <unordered_map>
#include <vector>
#include <Graphics/Context.h>
#include <Graphics/Parameters.h>
#include "d3d11_Convert.h"
#include "d3d11_Device.h"

namespace d3d11 {

	enum class TextureKind { Color, Depth };

	struct Texture
	{
		ComPtr<ID3D11Texture2D> tex;
		ComPtr<ID3D11ShaderResourceView> srv;
		ComPtr<ID3D11RenderTargetView> rtv;
		ComPtr<ID3D11DepthStencilView> dsv;
		ComPtr<ID3D11DepthStencilView> dsvReadOnly;
		ComPtr<ID3D11UnorderedAccessView> uav;

		TextureKind kind = TextureKind::Color;
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;	// format of the resource
		u32 bytesPerTexel = 0;
		u32 width = 0;
		u32 height = 0;
		u32 levels = 1;
		u32 samples = 1;
		u32 writes = 0;		// number of draws, clears and blits to this texture

		// Texture parameters. Defaults are those of OpenGL.
		u32 minFilter;
		u32 magFilter;
		u32 wrapS;
		u32 wrapT;
		u32 maxLevel = 1000;
		f32 maxAnisotropy = 1.0f;
		ID3D11SamplerState * sampler = nullptr;		// owned by the sampler cache

		// Used by a color texture instead of a depth buffer of another size.
		std::unique_ptr<Texture> ownDepth;

		// For such own depth buffer: the attached buffer, which it stands for,
		// and the number of writes to the attached buffer, when both had the same content.
		Texture * sharedDepth = nullptr;
		u32 sharedWrites = 0;

		// For the attached buffer: own depth buffer of a color texture, which has newer content.
		Texture * newestDepth = nullptr;

		Texture();
	};

	struct Framebuffer
	{
		u32 color = 0;
		u32 depth = 0;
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

		ID3D11SamplerState * sampler(Texture & _texture);

		void setUnpackAlignment(s32 _alignment) { m_unpackAlignment = _alignment; }
		s32 getUnpackAlignment() const { return m_unpackAlignment; }

		// The nearest supported number of samples, which is not greater than requested.
		u32 supportedSamples(u32 _requested) const;

		bool createTextureObject(Texture & _texture, bool _renderTarget, const D3D11_SUBRESOURCE_DATA * _data);

		// The depth buffer to draw to the framebuffer with. OpenGL allows color and depth of different sizes,
		// Direct3D does not. Then the color texture gets a depth buffer of its own.
		// Functions below copy the common part between it and the attached buffer, when the content is needed.
		Texture * depthFor(const Framebuffer & _framebuffer);

		// The same, but the returned depth buffer has the current content.
		// With _overwrite the caller is going to clear it, so the content is not copied.
		// Changes the state of the device context, so call it before the state is applied.
		Texture * syncDepth(const Framebuffer & _framebuffer, bool _overwrite);

		// Must be called before an attached depth buffer is read or written directly.
		void flushDepth(Texture & _shared);

		// Must be called for each draw or clear, which writes to a buffer returned by depthFor().
		void depthWritten(Texture & _depth);

	private:
		struct UploadFormat {
			DXGI_FORMAT format;
			convert::Texels texels;
		};

		UploadFormat _uploadFormat(u32 _format, u32 _internalFormat, u32 _dataType) const;
		UploadFormat _uploadFormatFor(const Texture & _texture, u32 _format, u32 _dataType) const;
		void _releaseDepth(Texture & _texture);
		const u8 * _convert(convert::Texels _texels, const void * _data, u32 _width, u32 _height, u32 & _pitch);

		std::vector<std::unique_ptr<Texture>> m_textures;
		std::vector<u32> m_freeTextures;
		std::vector<std::unique_ptr<Framebuffer>> m_framebuffers;
		std::vector<u32> m_freeFramebuffers;
		std::unordered_map<u64, ComPtr<ID3D11SamplerState>> m_samplers;
		std::vector<u8> m_convertBuffer;
		s32 m_unpackAlignment = 4;
		bool m_has5551 = false;
		bool m_has4444 = false;
		bool m_has565 = false;
	};

	Resources & resources();
}
