#pragma once
#include <cstring>
#include <Types.h>

namespace vulkan {
namespace convert {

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
		case Texels::Copy2: return 2;
		case Texels::Copy8: return 8;
		case Texels::Copy16: return 16;
		default: return 4;
		}
	}

	inline void convertRow(Texels _t, const u8 * _src, u8 * _dst, u32 _width)
	{
		const auto convert16 = [&](auto _func) {
			for (u32 i = 0; i < _width; ++i) {
				u16 src;
				memcpy(&src, _src + i * 2, 2);
				const u32 dst = _func(src);
				memcpy(_dst + i * 4, &dst, 4);
			}
		};
		switch (_t) {
		case Texels::Rgba5551ToRgba8888: convert16(rgba5551ToRgba8888); break;
		case Texels::Rgba4444ToRgba8888: convert16(rgba4444ToRgba8888); break;
		case Texels::Rgb565ToRgba8888: convert16(rgb565ToRgba8888); break;
		case Texels::Rgb888ToRgba8888:
			for (u32 i = 0; i < _width; ++i) {
				memcpy(_dst + i * 4, _src + i * 3, 3);
				_dst[i * 4 + 3] = 0xFF;
			}
			break;
		default:
			memcpy(_dst, _src, size_t(_width) * sourceBytes(_t));
		}
	}

}
}
