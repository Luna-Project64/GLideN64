#pragma once
#include <memory>
#include <vector>
#include <CombinerKey.h>
#include <Graphics/OpenGLContext/GLSL/glsl_CombinerInputs.h>

namespace native {

	// It only parses combiner parameters, it does not depend on the shading language.
	using glsl::CombinerInputs;

	// Writes a group of values to native::constants().
	class UniformGroup {
	public:
		virtual ~UniformGroup() {}
		virtual void update() = 0;
	};

	typedef std::vector< std::unique_ptr<UniformGroup> > UniformGroups;

	class CombinerProgramUniformFactory
	{
	public:
		void buildUniforms(const CombinerInputs & _inputs,
			const CombinerKey & _key,
			UniformGroups & _uniforms) const;
	};

}
