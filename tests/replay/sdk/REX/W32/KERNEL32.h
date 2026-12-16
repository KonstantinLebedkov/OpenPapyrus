#pragma once
#include <windows.h>
namespace REX::W32 {
struct MEMORY_BASIC_INFORMATION {
	void* baseAddress; void* allocationBase; DWORD allocationProtect;
	WORD partitionID; SIZE_T regionSize; DWORD state,protect,type;
};
inline SIZE_T VirtualQuery(const void* p,MEMORY_BASIC_INFORMATION* out,SIZE_T n) {
	static_assert(sizeof(*out)==sizeof(::MEMORY_BASIC_INFORMATION));
	return ::VirtualQuery(p,reinterpret_cast<::MEMORY_BASIC_INFORMATION*>(out),n);
}
using ::GetModuleHandleW;
}
