#pragma once
#include <memory>
#include <string>
#include <vector>
#include <Combiner.h>
#include <Graphics/OpenGLContext/GLSL/glsl_CombinerInputs.h>
#include "d3d11_Device.h"
#include "d3d11_StateCache.h"

namespace graphics {
	class CombinerProgram;
}

namespace native {
	class CombinerProgramUniformFactory;
}

namespace hlsl {

	// CombinerInputs only parses combiner parameters, it does not depend on the shading language.
	using glsl::CombinerInputs;

	// Vertex shaders, which are shared by all programs.
	class VertexShaders
	{
	public:
		struct Shader
		{
			d3d11::ComPtr<ID3D11VertexShader> vs;
			d3d11::ComPtr<ID3D11InputLayout> layout;
		};

		VertexShaders();

		const Shader & get(bool _rect, bool _textured) const { return m_shaders[_rect ? 1 : 0][_textured ? 1 : 0]; }

	private:
		Shader m_shaders[2][2];
	};

	class CombinerProgramBuilder
	{
	public:
		// Must be changed together with any change in generated code. Shader cache depends on it.
		static const u32 generatorVersion = 3;

		CombinerProgramBuilder();
		~CombinerProgramBuilder();

		graphics::CombinerProgram * buildCombinerProgram(Combiner & _color, Combiner & _alpha, const CombinerKey & _key);

		bool isObsolete() const;

		// Creates a program from compiled pixel shader. Returns nullptr if the code is not valid.
		static graphics::CombinerProgram * createProgram(const CombinerKey & _key,
			const CombinerInputs & _inputs,
			std::vector<char> && _code,
			const VertexShaders & _vertexShaders,
			const native::CombinerProgramUniformFactory & _uniformFactory);

		// Declaration of values, which are passed from vertex shader to pixel shader.
		static const char * interpolants();

	private:
		std::unique_ptr<VertexShaders> m_vertexShaders;
		std::unique_ptr<native::CombinerProgramUniformFactory> m_uniformFactory;
		u32 m_combinerOptionsBits;
	};

}
