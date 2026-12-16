#include "sdk/RE/N/NativeFunctionBase.h"
#include <cstdint>

struct Root {virtual ~Root()=default;};
using Lib=RE::BSScript::NF_util::NativeFunctionBase;
struct Secondary: Root, Lib {};
extern "C" __declspec(dllexport) const void* ObjectFor(unsigned n) {
	static Lib good,latent,script,value;
	static NativeFunctionBase global;
	static RE::BSScript::IFunction unknown;
	static Secondary adjusted;
	latent.latent=true;
	script.native=false;
	value.result=RE::BSScript::TypeInfo::RawType::kInt;
	switch(n){
	case 0:return &good;
	case 1:return &latent;
	case 2:return &script;
	case 3:return &value;
	case 4:return &global;
	case 5:return &unknown;
	case 6:return static_cast<Lib*>(&adjusted);
	default:return nullptr;
	}
}
