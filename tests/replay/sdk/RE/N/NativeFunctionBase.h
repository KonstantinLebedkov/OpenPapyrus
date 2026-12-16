#pragma once
#include <cstdint>
#include <cstddef>
#include <cassert>
// Standalone MSVC fixture. Slots 04/08 and field 42 follow the SDK layout.
namespace RE::BSScript {
struct TypeInfo {
	enum class RawType : std::uintptr_t { kNone, kObject, kString, kInt };
	RawType type{};
	TypeInfo(RawType value):type(value){}
	TypeInfo(const TypeInfo& t):type(t.type){}
	RawType GetRawType() const {return type;}
};
}
#define FIXTURE_FUNCTION \
public: \
	virtual ~IFunction() = default; \
	virtual void F1(){} virtual void F2(){} virtual void F3(){} \
	virtual RE::BSScript::TypeInfo GetReturnType() const {return result;} \
	virtual void F5(){} virtual void F6(){} virtual void F7(){} \
	virtual bool GetIsNative() const {return native;} \
	bool native{true}; RE::BSScript::TypeInfo::RawType result{}; \
	std::uint8_t rest[0x28]{};
#define FIXTURE_BASE \
public: \
	bool isStatic{}, tasklet{}, latent{}; \
	bool GetIsLatent() const {return latent;}
namespace RE::BSScript {
	class IFunction { FIXTURE_FUNCTION };
	namespace NF_util { class NativeFunctionBase : public IFunction { FIXTURE_BASE }; }
}
namespace BSScript {
	class IFunction { FIXTURE_FUNCTION };
	namespace NF_util { class NativeFunctionBase : public IFunction { FIXTURE_BASE }; }
	template<class O,class R,class P> class NativeFunction1 : public NF_util::NativeFunctionBase {};
}
class TESForm {};
class IFunction { FIXTURE_FUNCTION };
class NativeFunctionBase : public IFunction { FIXTURE_BASE };
static_assert(sizeof(RE::BSScript::IFunction)==0x40 && sizeof(BSScript::IFunction)==0x40);
