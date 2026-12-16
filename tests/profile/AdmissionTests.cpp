#include "../../src/hook/SaveEntry.h"
#include "../../src/profile/Profiler.h"
#include <barrier>
#include <cassert>
#include <cstdio>
#include <stdexcept>
#include <thread>
#include <windows.h>

using namespace OpenPapyrus;
extern "C" bool ManagerEntry(void*, int32_t, uint32_t, const char*);
extern "C" uint8_t FixtureSpace[24];
static Admission::SaveEntry hook;
static const OP_API_V3* api;
static int manager, vm, attempts, denied;
static uint64_t generation;
static const char slot[] = "Manual";
static bool probe() noexcept { return hook.Intact(); }
static const OP_API_V3* query() { return reinterpret_cast<const OP_API_V3*>(GetOpenPapyrusAPI(3)); }
static bool Route(void* self, int32_t kind, uint32_t flags, const char* name)
{
	return hook.Run(self, kind, flags, name);
}
extern "C" bool OriginalBody(void* self, int32_t kind, uint32_t flags, const char* name)
{
	assert(self == &manager && flags == 0x9b00cd75 && kind >= 2 && kind <= 5);
	assert(name == (kind == 2 ? slot : nullptr));
	++attempts;
	uint64_t token = 1;
	assert(api->begin_change(&vm, generation, &token) == OP_ACCESS_BUSY && !token);
	if (kind == 3) {
		assert(!ManagerEntry(&manager, 2, flags, slot));
	}
	if (kind == 5) {
		throw std::runtime_error("test unwind");
	}
	return kind != 4;
}

int main()
{
	Profile::SetVM(&vm);
	const auto before = query();
	assert(!before->begin_change && !(before->v2.base.capabilities & OP_CAP_SAVE_ADMISSION));
	auto site = reinterpret_cast<uint8_t*>(&ManagerEntry);
	auto notify = [] { ++denied; };
	auto write = [](uint8_t* dest, const uint8_t* data, size_t size, const uint8_t* expected) {
		if (std::memcmp(dest, expected, size)) {
			return false;
		}
		std::memcpy(dest, data, size);
		return true;
	};
	auto reserve = [](size_t n) { return n == sizeof(FixtureSpace) ? FixtureSpace : nullptr; };
	uint8_t conflict[10]{ 0xE9 };
	assert(!hook.Install(conflict, Route, notify, reserve, write, Admission::Flush) && conflict[0] == 0xE9);
	assert(!hook.Install(site, Route, notify, [](size_t) -> void* { return nullptr; }, write, Admission::Flush));
	DWORD old{}, ignored{};
	assert(VirtualProtect(site, static_cast<size_t>(reinterpret_cast<uintptr_t>(FixtureSpace) - reinterpret_cast<uintptr_t>(site)) + 24,
		PAGE_EXECUTE_READWRITE, &old));
	assert(hook.Install(site, Route, notify, reserve, write, Admission::Flush));
	Admission::probe.store(probe);
	api = query();
	assert(api != before && !before->begin_change && api->v2.base.size == 208);
	assert((api->v2.base.capabilities & OP_CAP_SAVE_ADMISSION) && api->begin_change && api->end_change);
	auto begin = api->begin_change;
	auto end = api->end_change;
	generation = api->v2.generation();
	uint64_t token{};
	assert(!begin(&manager, generation, &token) && !begin(&vm, generation + 1, &token));
	assert(!begin(&vm, generation, nullptr) && !end(0));
	uint64_t tokens[64]{};
	for (auto& t : tokens) {
		assert(begin(&vm, generation, &t) == OP_ACCESS_OK && t);
	}
	assert(begin(&vm, generation, &token) == OP_ACCESS_BUSY && !token);
	Lifecycle::Advance();
	assert(!begin(&vm, generation, &token));
	generation = api->v2.generation();
	for (auto t : tokens) {
		assert(!ManagerEntry(&manager, 2, 0x9b00cd75, slot));
		assert(end(t) == OP_ACCESS_OK && !end(t));
	}
	assert(!attempts && denied == 64);
	assert(ManagerEntry(&manager, 2, 0x9b00cd75, slot));
	assert(ManagerEntry(&manager, 3, 0x9b00cd75, nullptr));
	assert(!ManagerEntry(&manager, 4, 0x9b00cd75, nullptr));
	try {
		ManagerEntry(&manager, 5, 0x9b00cd75, nullptr);
		assert(false);
	} catch (const std::runtime_error&) {}
	assert(attempts == 4 && denied == 65);
	assert(begin(&vm, generation, &token) == OP_ACCESS_OK);
	assert(!end(tokens[0]) && Admission::state.load() == 1);
	FixtureSpace[0] ^= 1;
	uint64_t stale{};
	assert(query() == before && !begin(&vm, generation, &stale) && end(token) == OP_ACCESS_OK);
	FixtureSpace[0] ^= 1;
	assert(Admission::Flush(FixtureSpace, sizeof(FixtureSpace)));
	assert(VirtualProtect(site, static_cast<size_t>(reinterpret_cast<uintptr_t>(FixtureSpace) - reinterpret_cast<uintptr_t>(site)) + 24,
		old, &ignored));
	assert(query() == api && ManagerEntry(&manager, 2, 0x9b00cd75, slot));
	assert(begin(&vm, generation, &token) == OP_ACCESS_OK);
	std::atomic<uint32_t> released{};
	std::thread rival([&] { released += end(token); });
	released += end(token);
	rival.join();
	assert(released == 1 && !Admission::state.load());
	std::barrier sync(2);
	std::thread worker([&] {
		for (int i = 0; i < 50000; ++i) {
			sync.arrive_and_wait();
			const auto status = begin(&vm, generation, &token);
			assert(status == OP_ACCESS_OK || status == OP_ACCESS_BUSY);
			sync.arrive_and_wait();
			sync.arrive_and_wait();
			if (token) {
				assert(end(token) == OP_ACCESS_OK);
			}
			sync.arrive_and_wait();
		}
	});
	for (int i = 0; i < 50000; ++i) {
		sync.arrive_and_wait();
		if (!Admission::Attempt([&] {
			sync.arrive_and_wait();
			assert(!token);
			sync.arrive_and_wait();
			return true;
		}, [] {})) {
			sync.arrive_and_wait();
			assert(token);
			sync.arrive_and_wait();
		}
		sync.arrive_and_wait();
	}
	worker.join();
	assert(!Admission::state.load());
	std::puts("PASS: x64 Save_Impl fixture, forwarding, refusal, unwind, stale coverage, 64 leases and 50000 races");
}
