#include "../../src/profile/Control.h"
#include "../../src/profile/Checked.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <barrier>
#include <windows.h>

using namespace OpenPapyrus;
static const OP_API_V3* api;

struct Lock
{
	volatile long owner{}, count{};
	void Unlock()
	{
		assert(owner == static_cast<long>(GetCurrentThreadId()) && count == 1);
		_InterlockedExchange(&owner, 0);
		_InterlockedExchange(&count, 0);
	}
};
struct Array
{
	Lock lock;
	Lock& getLock() { return lock; }
};
struct Object
{
	std::atomic<uintptr_t> owningStack{};
	bool valid{ true }, initialized{ true }, constructed{ true };
	void UnlockPendingReset() { assert(owningStack.exchange(0) == 1); }
};
struct Function
{
	virtual ~Function() = default;
	virtual bool GetIsNative() const { return false; }
};
struct Script : Function { int descTable{}, instructions{}; };
struct Native : Function { bool GetIsNative() const override { return true; } };

struct VM
{
	Lock types;
	Script script;
	Array arrays[4];
	Object objects[2];
} machine;

static uint32_t Group(const void* vm, void* const* objects, uint32_t n, OP_GroupVisit visit, void* ctx)
{
	if (vm != &machine) {
		return 0;
	}
	Control::TryGuard guard(machine.types, GetCurrentThreadId());
	return guard && Control::VisitGroup<Object>(objects, n, [&] { visit(ctx, objects, n); });
}

static uint32_t Arrays(const void* vm, void* const* arrays, uint32_t n, OP_GroupVisit visit, void* ctx)
{
	return vm == &machine && Control::VisitArrays<Array>(arrays, n, GetCurrentThreadId(), [&] { visit(ctx, arrays, n); });
}

static uint32_t Metadata(const void* vm, OP_MetadataVisit visit, void* ctx)
{
	if (vm != &machine) {
		return OP_ACCESS_INVALID;
	}
	Control::TryGuard guard(machine.types, GetCurrentThreadId());
	if (!guard) {
		return OP_ACCESS_BUSY;
	}
	visit(ctx);
	return OP_ACCESS_OK;
}

static uint32_t View(const void* vm, const void* function, OP_ScriptView* out)
{
	return vm == &machine && Control::ScriptView<Script>(static_cast<const Function*>(function), out);
}

static void CheckView(void* ctx)
{
	OP_ScriptView view{};
	assert(machine.types.count == 1);
	assert(api->script_view(&machine, &machine.script, &view));
	assert(view.desc_table == &machine.script.descTable && view.instructions == &machine.script.instructions);
	assert(api->visit_metadata(&machine, CheckView, nullptr) == OP_ACCESS_BUSY);
	++*static_cast<unsigned*>(ctx);
}

static void Many(void* ctx, void* const* objects, uint32_t n, void* const* arrays, uint32_t m)
{
	assert(n == 2 && m == 4);
	for (uint32_t i = 0; i < n; ++i) {
		assert(static_cast<Object*>(objects[i])->owningStack == 1);
	}
	for (uint32_t i = 0; i < m; ++i) {
		assert(static_cast<Array*>(arrays[i])->lock.count == 1);
	}
	assert(api->visit_metadata(&machine, CheckView, nullptr) == OP_ACCESS_BUSY);
	assert(!api->visit_resources(&machine, objects, n, arrays, m, Many, nullptr));
	++*static_cast<unsigned*>(ctx);
}

static void One(void* ctx, void* const* arrays, uint32_t n)
{
	assert(n && static_cast<Array*>(arrays[0])->lock.count == 1);
	++*static_cast<unsigned*>(ctx);
}

static void Free()
{
	assert(!machine.types.count);
	for (auto& array : machine.arrays) {
		assert(!array.lock.count && !array.lock.owner);
	}
	for (auto& obj : machine.objects) {
		assert(!obj.owningStack);
	}
}

int main()
{
	api = reinterpret_cast<const OP_API_V3*>(GetOpenPapyrusAPI(3));
	assert(api && api->v2.base.size == 216);
	assert(api->visit_metadata(&machine, CheckView, nullptr) == OP_ACCESS_INVALID);
	Control::Install(Group, nullptr, nullptr);
	Control::InstallAccess(View, Metadata, Arrays);
	unsigned visits{};
	assert(api->visit_metadata(nullptr, CheckView, nullptr) == OP_ACCESS_INVALID);
	assert(api->visit_metadata(&visits, CheckView, nullptr) == OP_ACCESS_INVALID);
	assert(api->visit_metadata(&machine, CheckView, &visits) == OP_ACCESS_OK);
	assert(visits == 1);
	Function foreign;
	Native native;
	OP_ScriptView out{ &machine, &machine };
	assert(!api->script_view(&machine, &foreign, &out) && !out.desc_table && !out.instructions);
	assert(!api->script_view(&machine, &native, &out));
	assert(!api->script_view(&machine, nullptr, &out) && !api->script_view(&machine, &machine.script, nullptr));
	assert(!api->script_view(&native, &machine.script, &out));
	{
		Control::TryGuard held(machine.types, GetCurrentThreadId());
		assert(held && api->visit_metadata(&machine, CheckView, nullptr) == OP_ACCESS_BUSY);
	}
	void* objects[]{ &machine.objects[0], &machine.objects[1] };
	void* arrays[]{ &machine.arrays[0], &machine.arrays[1], &machine.arrays[2], &machine.arrays[3] };
	auto attempt = [&] { return api->visit_resources(&machine, objects, 2, arrays, 4, Many, &visits); };
	assert(!api->visit_arrays(&machine, arrays, 0, One, &visits));
	assert(!api->visit_arrays(&machine, nullptr, 1, One, &visits));
	assert(!api->visit_resources(&machine, nullptr, 0, arrays, 1, Many, &visits));
	assert(api->visit_arrays(&machine, arrays, 1, One, &visits));
	assert(attempt() && visits == 3);
	Free();
	for (auto& array : machine.arrays) {
		Control::TryGuard held(array.lock, GetCurrentThreadId());
		assert(held && !attempt() && array.lock.count == 1 && !machine.types.count);
		for (auto& obj : machine.objects) {
			assert(!obj.owningStack);
		}
	}
	Free();
	arrays[3] = arrays[0];
	assert(!attempt() && !api->visit_arrays(&machine, arrays, 4, One, &visits));
	Free();
	arrays[3] = nullptr;
	assert(!attempt());
	Free();
	arrays[3] = &machine.arrays[3];
	machine.objects[1].owningStack = 42;
	assert(!attempt() && machine.objects[1].owningStack == 42);
	machine.objects[1].owningStack = 0;
	Free();
	assert(visits == 3);
	std::barrier sync(2);
	std::thread other([&] {
		for (int i = 0; i < 1000; ++i) {
			{
				Control::TryGuard held(machine.arrays[3].lock, GetCurrentThreadId());
				assert(held);
				sync.arrive_and_wait();
				sync.arrive_and_wait();
			}
			sync.arrive_and_wait();
			sync.arrive_and_wait();
		}
	});
	for (int i = 0; i < 1000; ++i) {
		sync.arrive_and_wait();
		assert(!attempt() && !machine.types.count && !machine.objects[0].owningStack);
		sync.arrive_and_wait();
		sync.arrive_and_wait();
		assert(attempt());
		Free();
		sync.arrive_and_wait();
	}
	other.join();
	assert(visits == 1003);
	std::puts("PASS: script view, metadata refusal, arrays, mixed rollback and 1000 contention/recovery cycles");
}
