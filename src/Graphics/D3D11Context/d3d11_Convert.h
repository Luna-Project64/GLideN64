#pragma once
#include <cstring>
#include <Types.h>
#include <Graphics/NativeCommon/native_Convert.h>
#include "d3d11_Device.h"

// Conversions, which only Direct3D needs. The others are in native_Convert.h.
namespace d3d11 {
namespace convert {

	using namespace native::convert;

	/*---------------Depth-------------*/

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
