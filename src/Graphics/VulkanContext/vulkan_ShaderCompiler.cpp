#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <SPIRV/GlslangToSpv.h>
#include <Log.h>
#include "vulkan_ShaderCompiler.h"

namespace vulkan {

// Shaders of the OpenGL backend are linked by names, SPIR-V is linked by locations.
static const std::map<std::string, u32> & attributeLocations()
{
	static const std::map<std::string, u32> locations = {
		{ "aPosition", 0 }, { "aColor", 1 }, { "aTexCoord", 2 }, { "aNumLights", 3 }, { "aModify", 4 },
		{ "aRectPosition", 0 }, { "aTexCoord0", 1 }, { "aTexCoord1", 2 },
	};
	return locations;
}

static const std::map<std::string, u32> & varyingLocations()
{
	static const std::map<std::string, u32> locations = {
		{ "vShadeColor", 0 }, { "vTexCoord0", 1 }, { "vTexCoord1", 2 }, { "vLodTexCoord", 3 }, { "vNumLights", 4 },
		{ "v_rgbNW", 5 }, { "v_rgbNE", 6 }, { "v_rgbSW", 7 }, { "v_rgbSE", 8 }, { "v_rgbM", 9 },
	};
	return locations;
}

static const std::map<std::string, u32> & imageUnits()
{
	static const std::map<std::string, u32> units = {
		{ "uDepthImageZ", 2 }, { "uDepthImageDeltaZ", 3 },
	};
	return units;
}

namespace {

	// Rewrites decorations of SPIR-V.
	class Linker
	{
	public:
		Linker(ShaderStage _stage, const Spirv & _code) : m_stage(_stage), m_code(_code) {}

		bool link(Spirv & _result)
		{
			_collect();
			if (!_assign())
				return false;
			_write(_result);
			return true;
		}

	private:
		enum : u32 {
			opName = 5, opEntryPoint = 15, opFunction = 54, opTypeFirst = 19, opTypeLast = 39, opVariable = 59, opDecorate = 71, opMemberDecorate = 72,
			storageUniformConstant = 0, storageInput = 1, storageUniform = 2, storageOutput = 3,
			decorationRelaxedPrecision = 0, decorationBuiltIn = 11, decorationLocation = 30,
			decorationBinding = 33, decorationDescriptorSet = 34,
			headerSize = 5
		};

		struct Variable
		{
			u32 id;
			u32 storage;
		};

		template <typename F>
		void _forEach(F _func) const
		{
			for (size_t pos = headerSize; pos < m_code.size();) {
				const u32 count = m_code[pos] >> 16;
				if (count == 0 || pos + count > m_code.size())
					return;
				_func(m_code[pos] & 0xFFFF, &m_code[pos], count);
				pos += count;
			}
		}

		void _collect()
		{
			_forEach([this](u32 _op, const u32 * _words, u32 _count) {
				if (_op == opName && _count > 2)
					m_names[_words[1]] = reinterpret_cast<const char *>(_words + 2);
				else if (_op == opVariable && _count > 3)
					m_variables.push_back({ _words[2], _words[3] });
			});

			// A literal may look like an identifier, then an unused variable is just kept.
			std::set<u32> used;
			bool inFunction = false;
			_forEach([&](u32 _op, const u32 * _words, u32 _count) {
				inFunction |= _op == opFunction;
				if (inFunction)
					used.insert(_words + 1, _words + _count);
			});
			// The previous stage may not write all declared inputs, which is an error in Vulkan.
			const auto isUnused = [&used](const Variable & _variable) {
				return (_variable.storage == storageInput || _variable.storage == storageUniformConstant) &&
					used.count(_variable.id) == 0;
			};
			for (const Variable & variable : m_variables) {
				if (isUnused(variable))
					m_unused.insert(variable.id);
			}
			m_variables.erase(std::remove_if(m_variables.begin(), m_variables.end(), isUnused), m_variables.end());
		}

		void _decorate(u32 _id, u32 _decoration, u32 _value)
		{
			m_added.insert(m_added.end(), { (4u << 16) | opDecorate, _id, _decoration, _value });
			m_decorated.insert(_id);
		}

		bool _assignLocation(const Variable & _variable, const std::map<std::string, u32> & _locations)
		{
			const std::string & name = m_names[_variable.id];
			// Blocks of built-in variables have no name.
			if (name.empty() || name.compare(0, 3, "gl_") == 0)
				return true;
			const auto iter = _locations.find(name);
			if (iter == _locations.end()) {
				LOG(LOG_ERROR, "Vulkan: no location for shader variable %s\n", name.c_str());
				return false;
			}
			_decorate(_variable.id, decorationLocation, iter->second);
			return true;
		}

		bool _assign()
		{
			static const std::map<std::string, u32> targets = { { "fragColor", 0 } };
			const bool vertex = m_stage == ShaderStage::Vertex;
			std::map<std::string, u32> samplers;
			bool result = true;
			for (const Variable & variable : m_variables) {
				switch (variable.storage) {
				case storageInput:
					result &= _assignLocation(variable, vertex ? attributeLocations() : varyingLocations());
					break;
				case storageOutput:
					result &= _assignLocation(variable, vertex ? varyingLocations() : targets);
					break;
				case storageUniform:
					_decorate(variable.id, decorationDescriptorSet, bindings::uniformSet);
					_decorate(variable.id, decorationBinding, static_cast<u32>(m_stage));
					break;
				case storageUniformConstant: {
					const std::string & name = m_names[variable.id];
					const auto iter = imageUnits().find(name);
					_decorate(variable.id, decorationDescriptorSet, bindings::textureSet);
					if (iter != imageUnits().end())
						_decorate(variable.id, decorationBinding, bindings::firstImage + iter->second);
					else
						samplers[name] = variable.id;
				}
				break;
				}
			}
			u32 binding = 0;
			for (const auto & sampler : samplers)
				_decorate(sampler.second, decorationBinding, binding++);
			if (binding > bindings::firstImage) {
				LOG(LOG_ERROR, "Vulkan: too many textures in a shader\n");
				return false;
			}
			return result;
		}

		bool _isDropped(u32 _op, const u32 * _words) const
		{
			if (_op == opVariable)
				return m_unused.count(_words[2]) != 0;
			if ((_op == opName || _op == opDecorate) && m_unused.count(_words[1]) != 0)
				return true;
			// Desktop OpenGL ignores precision qualifiers, and the shaders rely on that.
			if (_op == opMemberDecorate)
				return _words[3] == decorationRelaxedPrecision;
			if (_op != opDecorate)
				return false;
			const u32 decoration = _words[2];
			if (decoration == decorationRelaxedPrecision)
				return true;
			return m_decorated.count(_words[1]) != 0 && (decoration == decorationLocation ||
				decoration == decorationBinding || decoration == decorationDescriptorSet);
		}

		void _writeEntryPoint(Spirv & _result, const u32 * _words, u32 _count) const
		{
			const size_t start = _result.size();
			const u32 nameSize = static_cast<u32>(strlen(reinterpret_cast<const char *>(_words + 3))) / 4 + 1;
			for (u32 i = 0; i < _count; ++i) {
				if (i < 3 + nameSize || m_unused.count(_words[i]) == 0)
					_result.push_back(_words[i]);
			}
			_result[start] = (static_cast<u32>(_result.size() - start) << 16) | opEntryPoint;
		}

		void _write(Spirv & _result)
		{
			_result.assign(m_code.begin(), m_code.begin() + headerSize);
			bool added = false;
			_forEach([&](u32 _op, const u32 * _words, u32 _count) {
				if (!added && (_op == opDecorate || _op == opMemberDecorate || (_op >= opTypeFirst && _op <= opTypeLast))) {
					_result.insert(_result.end(), m_added.begin(), m_added.end());
					added = true;
				}
				if (_op == opEntryPoint)
					_writeEntryPoint(_result, _words, _count);
				else if (!_isDropped(_op, _words))
					_result.insert(_result.end(), _words, _words + _count);
			});
		}

		const ShaderStage m_stage;
		const Spirv & m_code;
		std::map<u32, std::string> m_names;
		std::vector<Variable> m_variables;
		std::set<u32> m_decorated;
		std::set<u32> m_unused;
		Spirv m_added;
	};

	struct GlslangProcess
	{
		GlslangProcess() { glslang::InitializeProcess(); }
		~GlslangProcess() { glslang::FinalizeProcess(); }
	};

}

static void logShader(const std::string & _source, const char * _message)
{
	LOG(LOG_ERROR, "Vulkan: shader error: %s\n", _message);
	LOG(LOG_ERROR, "%s\n", _source.c_str());
}

Spirv compileShader(ShaderStage _stage, const std::string & _source)
{
	static GlslangProcess process;

	const EShLanguage language = _stage == ShaderStage::Vertex ? EShLangVertex : EShLangFragment;
	const char * source = _source.c_str();
	const EShMessages messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);

	glslang::TShader shader(language);
	shader.setStrings(&source, 1);
	shader.setEnvInput(glslang::EShSourceGlsl, language, glslang::EShClientVulkan, 100);
	shader.setEnvInputVulkanRulesRelaxed();
	shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);
	shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_3);
	shader.setAutoMapLocations(true);
	shader.setAutoMapBindings(true);
	if (!shader.parse(GetDefaultResources(), 450, false, messages)) {
		logShader(_source, shader.getInfoLog());
		return Spirv();
	}

	glslang::TProgram program;
	program.addShader(&shader);
	if (!program.link(messages)) {
		logShader(_source, program.getInfoLog());
		return Spirv();
	}

	std::vector<unsigned int> code;
	glslang::GlslangToSpv(*program.getIntermediate(language), code);

	Spirv result;
	const Spirv compiled(code.begin(), code.end());
	if (compiled.size() <= 5 || !Linker(_stage, compiled).link(result)) {
		logShader(_source, "can't link");
		return Spirv();
	}
	return result;
}

std::string getShaderCompilerVersion()
{
	const glslang::Version version = glslang::GetVersion();
	// Increase the last number, when the result of compileShader() changes.
	return "glslang " + std::to_string(version.major) + "." + std::to_string(version.minor) + "." +
		std::to_string(version.patch) + " linker 1";
}

}
