#pragma once
#include <memory>
#include <Combiner.h>
#include <Types.h>
#include <Graphics/NativeCommon/native_UniformFactory.h>

namespace graphics {
	class CombinerProgram;
}

namespace msl {

	// CombinerInputs only parses combiner parameters, it does not depend on the shading language.
	using glsl::CombinerInputs;

	class VertexShaders;

	class CombinerProgramBuilder
	{
	public:
		CombinerProgramBuilder();
		~CombinerProgramBuilder();

		graphics::CombinerProgram * buildCombinerProgram(Combiner & _color, Combiner & _alpha, const CombinerKey & _key);

		bool isObsolete() const;

	private:
		std::unique_ptr<VertexShaders> m_vertexShaders;
		std::unique_ptr<native::CombinerProgramUniformFactory> m_uniformFactory;
		u32 m_combinerOptionsBits;
	};

}
