#pragma once
#include <algorithm>
#include <cstring>
#include <Types.h>
#include <gSP.h>
#include <GraphicsDrawer.h>
#include "d3d11_Device.h"

/*
All differences between conventions of the core, which are those of OpenGL, and conventions
of Direct3D are resolved here, on the CPU. Shaders get data, which is ready to use.

Textures keep the memory layout of OpenGL: row 0 is the bottom row of the picture.
Only the window is upside down compared to that, so everything, what is drawn to the window, is mirrored.
*/
namespace d3d11 {
namespace convert {

	/*---------------Vertices-------------*/

	struct TriVertex
	{
		f32 x, y, z, w;
		f32 r, g, b, a;
		f32 s, t;
		f32 numLights;
		f32 clipDistance;
	};
	static_assert(sizeof(TriVertex) == 48, "TriVertex must match the input layout");

	struct RectVertexD3D
	{
		f32 x, y, z, w;
		f32 s0, t0;
		f32 s1, t1;
	};
	static_assert(sizeof(RectVertexD3D) == 32, "RectVertexD3D must match the input layout");

	// Parameters, which are the same for all vertices of a draw call.
	struct TriangleParams
	{
		f32 screenScaleX = 0.0f;	// calcCoordsScales() * 2
		f32 screenScaleY = 0.0f;
		f32 fogScale = 0.0f;
		f32 fogOffset = 0.0f;
		s32 fogUsage = 0;			// 0 - no fog, 1 - fog in alpha, 2 - fog in color
		f32 numLights = 0.0f;
		bool texturePersp = true;
		bool clipNearPlane = false;	// NoNearPlaneClipping mode needs the clip distance
		bool flatColors = false;
		bool targetIsWindow = false;
	};

	inline f32 calcFog(f32 _z, f32 _w, bool _zModified, f32 _scale, f32 _offset)
	{
		f32 fog;
		if (_z < -_w && !_zModified)
			fog = _offset - _scale;
		else if (_w != 0.0f)
			fog = _z / _w * _scale + _offset;
		else
			fog = _z * _scale > 0.0f ? 1.0f : 0.0f;
		return std::min(std::max(fog, 0.0f), 1.0f);
	}

	inline void convertTriangleVertex(const SPVertex & _src, const TriangleParams & _params, TriVertex & _dst)
	{
		const bool zModified = (_src.modify & MODIFY_Z) != 0;

		f32 x = _src.x;
		f32 y = _src.y;
		f32 z = _src.z;
		const f32 w = _src.w;
		if ((_src.modify & MODIFY_XY) != 0) {
			// Screen coordinates
			x = (_params.screenScaleX * x - 1.0f) * w;
			y = (1.0f - _params.screenScaleY * y) * w;
		}
		if (zModified)
			z *= w;

		_dst.x = x;
		_dst.y = _params.targetIsWindow ? -y : y;
		_dst.z = 0.5f * (z + w);
		_dst.w = w;
		_dst.clipDistance = _params.clipNearPlane ? w - z : 1.0f;

		if (_params.flatColors) {
			_dst.r = _src.flat_r;
			_dst.g = _src.flat_g;
			_dst.b = _src.flat_b;
			_dst.a = _src.flat_a;
		} else {
			_dst.r = _src.r;
			_dst.g = _src.g;
			_dst.b = _src.b;
			_dst.a = _src.a;
		}

		if (_params.fogUsage != 0) {
			const f32 fog = calcFog(_src.z, w, zModified, _params.fogScale, _params.fogOffset);
			if (_params.fogUsage == 1)
				_dst.a = fog;
			else
				_dst.r = _dst.g = _dst.b = fog;
		}

		const f32 stScale = (!_params.texturePersp && (_src.modify & MODIFY_ST) == 0) ? 0.5f : 1.0f;
		_dst.s = _src.s * stScale;
		_dst.t = _src.t * stScale;

		_dst.numLights = (_src.modify & MODIFY_RGBA) != 0 ? 0.0f : _params.numLights;
	}

	inline void convertRectVertex(const RectVertex & _src, bool _targetIsWindow, RectVertexD3D & _dst)
	{
		_dst.x = _src.x;
		_dst.y = _targetIsWindow ? _src.y : -_src.y;
		_dst.z = 0.5f * (_src.z + _src.w);
		_dst.w = _src.w;
		_dst.s0 = _src.s0;
		_dst.t0 = _src.t0;
		_dst.s1 = _src.s1;
		_dst.t1 = _src.t1;
	}

	/*---------------Viewport and scissor-------------*/

	// Returns the top row of a rectangle, which starts in row _y.
	inline s32 topRow(s32 _y, s32 _height, bool _targetIsWindow, u32 _windowHeight)
	{
		return _targetIsWindow ? static_cast<s32>(_windowHeight) - _y - _height : _y;
	}

	/*---------------Depth-------------*/

	// The core gives scale and offset for depth in range [-1, 1]. Depth of Direct3D is in range [0, 1].
	inline void convertDepthScale(f32 _scale, f32 _offset, f32 & _dstScale, f32 & _dstOffset)
	{
		_dstScale = 2.0f * _scale;
		_dstOffset = _offset - _scale;
	}

	inline f32 depth24ToFloat(u32 _depthStencil)
	{
		return static_cast<f32>(_depthStencil & 0x00FFFFFF) / 16777215.0f;
	}

	/*---------------Texels-------------*/

	// RRRRRGGGGGBBBBBA -> ARRRRRGGGGGBBBBB
	inline u16 rgba5551ToBgra5551(u16 _c) { return static_cast<u16>((_c >> 1) | (_c << 15)); }

	// RRRRGGGGBBBBAAAA -> AAAARRRRGGGGBBBB
	inline u16 rgba4444ToBgra4444(u16 _c) { return static_cast<u16>((_c >> 4) | (_c << 12)); }

	inline u32 rgba5551ToRgba8888(u16 _c)
	{
		const u32 r = _c >> 11, g = (_c >> 6) & 31, b = (_c >> 1) & 31;
		return ((r << 3) | (r >> 2)) | (((g << 3) | (g >> 2)) << 8) | (((b << 3) | (b >> 2)) << 16) | ((_c & 1) ? 0xFF000000u : 0u);
	}

	inline u32 rgba4444ToRgba8888(u16 _c)
	{
		return ((_c >> 12) * 17u) | ((((_c >> 8) & 15) * 17u) << 8) | ((((_c >> 4) & 15) * 17u) << 16) | (((_c & 15) * 17u) << 24);
	}

	inline u32 rgb565ToRgba8888(u16 _c)
	{
		const u32 r = _c >> 11, g = (_c >> 5) & 63, b = _c & 31;
		return ((r << 3) | (r >> 2)) | (((g << 2) | (g >> 4)) << 8) | (((b << 3) | (b >> 2)) << 16) | 0xFF000000u;
	}

	enum class Texels {
		Copy1, Copy2, Copy4, Copy8, Copy16,	// number of bytes
		Rgba5551ToBgra5551,
		Rgba4444ToBgra4444,
		Rgba5551ToRgba8888,
		Rgba4444ToRgba8888,
		Rgb565ToRgba8888,
		Rgb888ToRgba8888,
	};

	inline u32 sourceBytes(Texels _t)
	{
		switch (_t) {
		case Texels::Copy1: return 1;
		case Texels::Rgb888ToRgba8888: return 3;
		case Texels::Copy4: return 4;
		case Texels::Copy8: return 8;
		case Texels::Copy16: return 16;
		default: return 2;
		}
	}

	inline u32 resultBytes(Texels _t)
	{
		switch (_t) {
		case Texels::Copy1: return 1;
		case Texels::Copy2:
		case Texels::Rgba5551ToBgra5551:
		case Texels::Rgba4444ToBgra4444: return 2;
		case Texels::Copy8: return 8;
		case Texels::Copy16: return 16;
		default: return 4;
		}
	}

	inline bool isPlainCopy(Texels _t) { return _t <= Texels::Copy16; }

	inline void convertRow(Texels _t, const u8 * _src, u8 * _dst, u32 _width)
	{
		const auto convert16 = [&](auto * _out, auto _func) {
			for (u32 i = 0; i < _width; ++i) {
				u16 c;
				memcpy(&c, _src + i * 2, 2);
				_out[i] = _func(c);
			}
		};
		switch (_t) {
		case Texels::Rgba5551ToBgra5551: convert16(reinterpret_cast<u16 *>(_dst), rgba5551ToBgra5551); break;
		case Texels::Rgba4444ToBgra4444: convert16(reinterpret_cast<u16 *>(_dst), rgba4444ToBgra4444); break;
		case Texels::Rgba5551ToRgba8888: convert16(reinterpret_cast<u32 *>(_dst), rgba5551ToRgba8888); break;
		case Texels::Rgba4444ToRgba8888: convert16(reinterpret_cast<u32 *>(_dst), rgba4444ToRgba8888); break;
		case Texels::Rgb565ToRgba8888: convert16(reinterpret_cast<u32 *>(_dst), rgb565ToRgba8888); break;
		case Texels::Rgb888ToRgba8888:
			for (u32 i = 0; i < _width; ++i) {
				_dst[i * 4 + 0] = _src[i * 3 + 0];
				_dst[i * 4 + 1] = _src[i * 3 + 1];
				_dst[i * 4 + 2] = _src[i * 3 + 2];
				_dst[i * 4 + 3] = 0xFF;
			}
			break;
		default:
			memcpy(_dst, _src, size_t(_width) * sourceBytes(_t));
		}
	}

}
}
