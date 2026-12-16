#pragma once
#include <typeinfo>
#include <rttidata.h>
// The real SDK uses relocated game descriptors and the engine CRT.
// This fixture supplies the matching MSVC descriptors locally.
template<class T, class U> T skyrim_cast(U* p) {
	return static_cast<T>(__RTDynamicCast(const_cast<void*>(static_cast<const void*>(p)),0,
		(void*)&typeid(BSScript::IFunction),(void*)&typeid(BSScript::NF_util::NativeFunctionBase),0));
}
