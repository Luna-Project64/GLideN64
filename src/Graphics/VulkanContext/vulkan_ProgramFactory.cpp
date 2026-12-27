#include <algorithm>
#include <cstring>
#include <istream>
#include <spirv_cross.hpp>
#include <Config.h>
#include <Log.h>
#include "vulkan_ProgramFactory.h"
#include "vulkan_StateCache.h"

namespace vulkan {

static const int samplerLocation = 0x10000;
static const char * clipNearPlaneName = "uClipNearPlane";

/*---------------Program-------------*/

std::unique_ptr<Program> Program::create(const Spirv & _vertex, const Spirv & _fragment)
{
	std::unique_ptr<Program> res(new Program);
	if (_vertex.empty() || _fragment.empty() ||
		!res->_reflect(ShaderStage::Vertex, _vertex) || !res->_reflect(ShaderStage::Fragment, _fragment))
		return nullptr;
	res->m_code[0] = _vertex;
	res->m_code[1] = _fragment;
	res->m_program = device().dev().request_program(_vertex.data(), _vertex.size() * sizeof(u32),
		_fragment.data(), _fragment.size() * sizeof(u32));
	if (res->m_program == nullptr)
		return nullptr;
	res->m_clipLocation = res->locateUniform(clipNearPlaneName);
	return res;
}

Program::~Program()
{
	state().programDeleted(this);
}

bool Program::_reflect(ShaderStage _stage, const Spirv & _code)
{
	const u32 stage = static_cast<u32>(_stage);
	try {
		const spirv_cross::Compiler compiler(_code.data(), _code.size());
		const spirv_cross::ShaderResources resources = compiler.get_shader_resources();

		for (const auto & block : resources.uniform_buffers) {
			const spirv_cross::SPIRType & type = compiler.get_type(block.base_type_id);
			// Granite needs a size, which is a multiple of 16.
			m_blocks[stage].resize((compiler.get_declared_struct_size(type) + 15) & ~size_t(15));
			for (u32 i = 0; i < type.member_types.size(); ++i) {
				const std::string & name = compiler.get_member_name(type.self, i);
				auto iter = std::find_if(m_uniforms.begin(), m_uniforms.end(),
					[&](const Uniform & _uniform) { return _uniform.name == name; });
				if (iter == m_uniforms.end()) {
					m_uniforms.emplace_back();
					iter = m_uniforms.end() - 1;
					iter->name = name;
				}
				iter->offset[stage] = static_cast<s32>(compiler.type_struct_member_offset(type, i));
				iter->size[stage] = static_cast<u32>(compiler.get_declared_struct_member_size(type, i));
				if (!compiler.get_type(type.member_types[i]).array.empty())
					iter->stride[stage] = compiler.type_struct_member_array_stride(type, i);
			}
		}

		for (const auto & image : resources.sampled_images) {
			const spirv_cross::SPIRType & type = compiler.get_type(image.type_id);
			DummyKind kind = DummyKind::Float;
			if (type.image.ms)
				kind = DummyKind::Multisample;
			else if (compiler.get_type(type.image.type).basetype == spirv_cross::SPIRType::UInt)
				kind = DummyKind::Integer;
			m_samplers.push_back({ image.name, compiler.get_decoration(image.id, spv::DecorationBinding), 0, kind });
		}

		for (const auto & image : resources.storage_images) {
			const u32 binding = compiler.get_decoration(image.id, spv::DecorationBinding);
			m_images.push_back({ binding, binding - bindings::firstImage });
		}
	} catch (const std::exception & e) {
		LOG(LOG_ERROR, "Vulkan: can't parse a shader: %s\n", e.what());
		return false;
	}
	return true;
}

void Program::use()
{
	state().setProgram(this);
}

void Program::unuse()
{
	state().setProgram(nullptr);
}

int Program::locateUniform(const char * _name)
{
	std::string name(_name);
	u32 element = 0;
	const size_t bracket = name.find('[');
	if (bracket != std::string::npos) {
		element = static_cast<u32>(atoi(name.c_str() + bracket + 1));
		name.resize(bracket);
	}
	for (size_t i = 0; i < m_samplers.size(); ++i) {
		if (m_samplers[i].name == name)
			return samplerLocation + static_cast<int>(i);
	}
	for (u32 i = 0; i < m_uniforms.size(); ++i) {
		if (m_uniforms[i].name != name)
			continue;
		m_locations.emplace_back(i, element);
		return static_cast<int>(m_locations.size() - 1);
	}
	return -1;
}

void Program::_write(int _location, const void * _values, int _count)
{
	if (_location < 0 || _location >= static_cast<int>(m_locations.size()))
		return;
	const Uniform & uniform = m_uniforms[m_locations[_location].first];
	const u32 element = m_locations[_location].second;
	const u32 size = static_cast<u32>(_count) * 4;
	for (u32 stage = 0; stage < 2; ++stage) {
		const u32 offset = element * uniform.stride[stage];
		if (uniform.offset[stage] < 0 || offset + size > uniform.size[stage])
			continue;
		u8 * dst = m_blocks[stage].data() + uniform.offset[stage] + offset;
		if (memcmp(dst, _values, size) == 0)
			continue;
		memcpy(dst, _values, size);
		m_dirty[stage] = true;
	}
}

void Program::setUniform(int _location, const int * _values, int _count)
{
	if (_location >= samplerLocation) {
		m_samplers[_location - samplerLocation].unit = static_cast<u32>(_values[0]);
		return;
	}
	_write(_location, _values, _count);
}

void Program::setUniform(int _location, const float * _values, int _count)
{
	_write(_location, _values, _count);
}

void Program::uploadUniforms(Vulkan::CommandBuffer & _cmd, bool _rebind, bool _clipNearPlane)
{
	if (m_clipLocation >= 0 && m_clipNearPlane != static_cast<int>(_clipNearPlane)) {
		m_clipNearPlane = _clipNearPlane;
		_write(m_clipLocation, &m_clipNearPlane, 1);
	}
	for (u32 stage = 0; stage < 2; ++stage) {
		if (m_blocks[stage].empty() || !(_rebind || m_dirty[stage]))
			continue;
		void * dst = _cmd.allocate_constant_data(bindings::uniformSet, stage, m_blocks[stage].size());
		memcpy(dst, m_blocks[stage].data(), m_blocks[stage].size());
		m_dirty[stage] = false;
	}
}

/*---------------Binary-------------*/

namespace {
	struct BinaryHeader
	{
		u32 magic;
		u32 vertexSize;		// in words
		u32 fragmentSize;
		u32 checksum;
	};
}

static const u32 binaryMagic = 0x31564B56;
static const u32 maxShaderSize = 1024 * 1024;

static u32 calcChecksum(const u32 * _data, size_t _count, u32 _checksum)
{
	for (size_t i = 0; i < _count; ++i)
		_checksum = (_checksum ^ _data[i]) * 16777619u;
	return _checksum;
}

static u32 calcChecksum(const Spirv & _vertex, const Spirv & _fragment)
{
	return calcChecksum(_fragment.data(), _fragment.size(), calcChecksum(_vertex.data(), _vertex.size(), 2166136261u));
}

bool Program::getBinary(std::vector<char> & _buffer)
{
	const BinaryHeader header = { binaryMagic, static_cast<u32>(m_code[0].size()), static_cast<u32>(m_code[1].size()),
		calcChecksum(m_code[0], m_code[1]) };
	const auto append = [&_buffer](const void * _data, size_t _size) {
		const char * data = static_cast<const char *>(_data);
		_buffer.insert(_buffer.end(), data, data + _size);
	};
	append(&header, sizeof(header));
	append(m_code[0].data(), m_code[0].size() * sizeof(u32));
	append(m_code[1].data(), m_code[1].size() * sizeof(u32));
	return true;
}

std::unique_ptr<glsl::Program> ProgramFactory::loadProgram(std::istream & _is, const glsl::ProgramParams &)
{
	BinaryHeader header = {};
	_is.read(reinterpret_cast<char *>(&header), sizeof(header));
	if (!_is || header.magic != binaryMagic || header.vertexSize > maxShaderSize || header.fragmentSize > maxShaderSize)
		return nullptr;
	Spirv vertex(header.vertexSize), fragment(header.fragmentSize);
	_is.read(reinterpret_cast<char *>(vertex.data()), vertex.size() * sizeof(u32));
	_is.read(reinterpret_cast<char *>(fragment.data()), fragment.size() * sizeof(u32));
	if (!_is || header.checksum != calcChecksum(vertex, fragment))
		return nullptr;
	return Program::create(vertex, fragment);
}

std::vector<std::string> ProgramFactory::getStorageVersions() const
{
	return {
		getShaderCompilerVersion(),
		device().supportsClipDistance() ? "clip distance" : "no clip distance"
	};
}

/*---------------ProgramFactory-------------*/

namespace {
	class VertexShader : public glsl::VertexShader
	{
	public:
		explicit VertexShader(Spirv && _code) : code(std::move(_code)) {}

		const Spirv code;
	};
}

// Converts results of a vertex shader from conventions of OpenGL.
static std::string convertVertexShader(std::string _source)
{
	const size_t clip = _source.find("gl_ClipDistance[0] =");
	if (clip != std::string::npos) {
		if (device().supportsClipDistance()) {
			// OpenGL ignores the clip distance until it is enabled.
			_source.insert(_source.find(';', clip) + 1,
				std::string("\n  if (") + clipNearPlaneName + " == 0) gl_ClipDistance[0] = 1.0;");
			_source.insert(_source.find("void main()"), std::string("uniform int ") + clipNearPlaneName + ";\n");
		} else {
			_source.erase(clip, _source.find(';', clip) + 1 - clip);
		}
	}
	_source.insert(_source.rfind('}'), "  gl_Position.z = 0.5*(gl_Position.z + gl_Position.w);\n");
	return _source;
}

std::unique_ptr<glsl::VertexShader> ProgramFactory::createVertexShader(const std::string & _source)
{
	return std::unique_ptr<glsl::VertexShader>(new VertexShader(
		compileShader(ShaderStage::Vertex, convertVertexShader(_source))));
}

std::unique_ptr<glsl::Program> ProgramFactory::createProgram(const glsl::VertexShader & _vertexShader,
	const std::string & _fragmentSource, const glsl::ProgramParams &)
{
	std::unique_ptr<glsl::Program> res = Program::create(static_cast<const VertexShader &>(_vertexShader).code,
		compileShader(ShaderStage::Fragment, _fragmentSource));
	if (!res) {
		LOG(LOG_ERROR, "Vulkan: can't create a program\n");
		// The callers don't expect a failure. This program draws nothing visible.
		static const Spirv vertex = compileShader(ShaderStage::Vertex,
			"#version 450\nvoid main() { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); }\n");
		static const Spirv fragment = compileShader(ShaderStage::Fragment,
			"#version 450\nout vec4 fragColor;\nvoid main() { fragColor = vec4(0.0); }\n");
		res = Program::create(vertex, fragment);
	}
	return res;
}

/*---------------GLInfo-------------*/

opengl::GLInfo getGLInfo()
{
	opengl::GLInfo info;
	info.majorVersion = 4;
	info.minorVersion = 5;
	info.imageTextures = info.fragment_interlock = device().supportsInterlock();
	info.bufferStorage = true;
	info.texStorage = true;
	info.shaderStorage = config.generalEmulation.enableShadersStorage != 0;
	info.msaa = true;
	info.depthTexture = true;
	if (config.frameBufferEmulation.N64DepthCompare != 0 && !info.imageTextures) {
		config.frameBufferEmulation.N64DepthCompare = 0;
		LOG(LOG_WARNING, "Vulkan: N64 depth compare needs VK_EXT_fragment_shader_interlock, which is not supported\n");
	}
	return info;
}

}
