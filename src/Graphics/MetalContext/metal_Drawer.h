#pragma once
#include <Graphics/Context.h>

namespace metal {

	// Converts vertices and draws them.
	void drawTriangles(const graphics::Context::DrawTriangleParameters & _params);
	void drawRects(const graphics::Context::DrawRectParameters & _params);
	void drawLine(const SPVertex * _vertices);
}
