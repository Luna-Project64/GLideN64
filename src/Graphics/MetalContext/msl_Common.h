#pragma once
#include <string>
#include <vector>
#include "metal_Program.h"

/*
Parts of Metal shaders, which are the same for all programs.

The code of a fragment shader is written as members of a structure. Then its functions see constants,
textures and interpolated values as if these were global, as in other shading languages.
*/
namespace msl {

	// Vertex shaders, which are shared by all programs.
	class VertexShaders
	{
	public:
		VertexShaders();
		const metal::VertexShader & get(bool _rect, bool _textured) const { return m_shaders[_rect ? 1 : 0][_textured ? 1 : 0]; }

	private:
		metal::VertexShader m_shaders[2][2];
	};

	struct FragmentShader
	{
		struct Texture
		{
			u32 unit;
			const char * type;
			const char * name;
		};

		std::vector<Texture> textures;
		// Members of the structure. There must be function "bool run()", which sets fragColor, and fragDepth
		// if the shader writes depth, and changes imageZ and imageDeltaZ if the shader uses depth images.
		// It returns false to discard the pixel.
		std::string code;
		bool writesDepth = false;
		bool usesImages = false;

		// The whole source for metal::Program.
		std::string source() const;
	};
}
