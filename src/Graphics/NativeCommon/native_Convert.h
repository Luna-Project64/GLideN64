#pragma once
#include <algorithm>
#include <Types.h>
#include <gSP.h>
#include <GraphicsDrawer.h>

/*
All differences between conventions of the core, which are those of OpenGL, and conventions
of Direct3D and Metal are resolved here, on the CPU. Shaders get data, which is ready to use.

Textures keep the memory layout of OpenGL: row 0 is the bottom row of the picture.
Only the window is upside down compared to that, so everything, what is drawn to the window, is mirrored.
*/
namespace native {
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
	static_assert(sizeof(TriVertex) == 48, "TriVertex must match input layouts of all backends");

	struct RectVertexNative
	{
		f32 x, y, z, w;
		f32 s0, t0;
		f32 s1, t1;
	};
	static_assert(sizeof(RectVertexNative) == 32, "RectVertexNative must match input layouts of all backends");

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

	inline void convertRectVertex(const RectVertex & _src, bool _targetIsWindow, RectVertexNative & _dst)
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

	// The core gives scale and offset for depth in range [-1, 1]. Depth of native APIs is in range [0, 1].
	inline void convertDepthScale(f32 _scale, f32 _offset, f32 & _dstScale, f32 & _dstOffset)
	{
		_dstScale = 2.0f * _scale;
		_dstOffset = _offset - _scale;
	}

}
}
