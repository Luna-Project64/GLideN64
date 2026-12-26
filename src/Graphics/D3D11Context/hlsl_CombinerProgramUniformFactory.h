#pragma once
#include "hlsl_CombinerProgramImpl.h"

namespace hlsl {

	class CombinerProgramUniformFactory
	{
	public:
		void buildUniforms(const CombinerInputs & _inputs,
			const CombinerKey & _key,
			UniformGroups & _uniforms) const;
	};

}
