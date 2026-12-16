#include "../../src/profile/Control.h"
#include "../../src/profile/Lifecycle.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <thread>
#include <string>
#include <vector>
#include <windows.h>

namespace lifecycle = OpenPapyrus::Lifecycle;
namespace RE::BSScript::Internal { struct VirtualMachine {}; }
struct Function;
struct Frame { Frame* previousFrame; Function* owningFunction; };
struct Stack { uint32_t stackID, frames; Frame* top; };
static const OP_API_V3* api;
static int vmData;
static std::atomic<unsigned> begins{}, ends{}, calls{};
static std::atomic<bool> pauseInside{}, entered{};
static thread_local uint64_t stamp;
static thread_local int phase;
struct Function {
 bool GetIsNative() const {return true;}
	std::string script = "Script", name = "Name";
	const auto& GetObjectTypeName() const { return script; }
	const auto& GetName() const { return name; }
	int Call(const std::shared_ptr<Stack>& stack, int, RE::BSScript::Internal::VirtualMachine* vm, bool tasklet) {
		assert(phase == 2 && stack->top->owningFunction == this && (void*)vm == &vmData);
		phase = 0;
		++calls;
		return tasklet ? 3 : 0;
	}
};
static int Invoke(const std::shared_ptr<Stack>& stack, Function* fn, bool tasklet)
{
	auto vm = &vmData;
	int logger = 0;
#include "EntryAdapter.inc"
	return invoke();
}
static uint64_t Begin(void*, const OP_Begin* b)
{
	auto& e = *reinterpret_cast<const OP_ProfileEntryBegin*>(b);
	auto& h = b->boundary;
	assert(!phase && h.operation == OP_PROFILE_ENTRY && h.vm == &vmData && h.thread_id == GetCurrentThreadId());
	assert(h.ticket.generation == api->v2.generation() && h.ticket.stack_id && !h.ticket.lifetime && h.depth == 8 && !b->self);
	assert(e.timestamp_ns && e.timestamp_ns >= stamp);
	stamp = e.timestamp_ns;
	auto f = static_cast<const Frame*>(b->frame);
	assert(f && f->owningFunction->script == b->script && f->owningFunction->name == b->function);
	for (unsigned n = h.depth; n; --n) {
		assert(f && f->owningFunction->name == "Name" + std::to_string(n));
		f = f->previousFrame;
	}
	assert(!f);
	++begins;
	phase = 1;
	if (pauseInside.load()) {
		entered = true;
		while (pauseInside.load()) std::this_thread::yield();
	}
	return h.work_id;
}
static void End(void*, const OP_End* e, uint64_t cookie)
{
	assert(phase == 1 && e->status == OP_OK && cookie && e->boundary.work_id == cookie && e->result == -1);
	++ends;
	phase = 2;
}
static void Worker(unsigned id, int n)
{
	Function functions[8];
	Frame chain[8];
	for (int i = 0; i < 8; ++i) {
		functions[i].name += std::to_string(i+1);
		chain[i] = { i ? chain+i-1 : nullptr, functions+i };
	}
	auto stack = std::make_shared<Stack>(id, 8u, chain+7);
	for(int i=0;i<n;++i) assert(Invoke(stack,functions+7,i%2!=0)==(i%2?3:0));
	lifecycle::Removals removals;
	removals.Capture(&vmData, stack.get(), id, 8, 0, OP_REMOVED);
}
int main()
{
	static_assert(sizeof(OP_ProfileEntryBegin)==104 && offsetof(OP_ProfileEntryBegin, timestamp_ns)==96);
	static_assert(!(OP_PROFILE_ENTRY & (uint32_t(OP_SCOPES)|uint32_t(OP_OPERATIONS))));
	api = reinterpret_cast<const OP_API_V3*>(GetOpenPapyrusAPI(3));
	assert(api && api->v2.base.size==216 && (api->capabilities2 & OP_CAP2_CPU_SLICE) && (api->v2.base.capabilities & OP_CAP_PROFILE_ENTRY));
	OP_Listener listener{sizeof(OP_Listener),OP_PROFILE_ENTRY,nullptr,Begin,End};
	auto old = reinterpret_cast<const OP_API_V2*>(GetOpenPapyrusAPI(2));
	assert(!(old->base.capabilities & OP_CAP_PROFILE_ENTRY) && !old->listen(&listener));
	static std::atomic<unsigned> slices{};
	OP_Listener cpu{sizeof(OP_Listener), OP_CPU_SLICE, nullptr,
		[](void*,const OP_Begin* b)->uint64_t{
			assert(phase==2 && b->boundary.flags==OP_CPU_NATIVE && b->boundary.depth==8);
			assert(b->boundary.thread_id==GetCurrentThreadId() && b->frame && b->function);
			return b->boundary.work_id;
		},
		[](void*,const OP_End* e,uint64_t c){
			assert(phase==0 && e->boundary.work_id==c && e->boundary.thread_id==GetCurrentThreadId());
			assert(e->boundary.flags==OP_CPU_NATIVE && e->status==OP_OK);
			++slices;
		}};
	auto cpuToken=api->v2.listen(&cpu);
	assert(cpuToken && !old->listen(&cpu));
	auto token=api->v2.listen(&listener);
	assert(token && lifecycle::Enabled(OP_PROFILE_ENTRY));
	std::vector<std::thread> workers;
	for (unsigned i=1;i<=8;++i) workers.emplace_back(Worker,i,5000);
	for (auto& worker:workers) worker.join();
	assert(begins==40000 && ends==begins && calls==begins);
	lifecycle::Advance();
	pauseInside=true;
	std::thread final(Worker,1,1);
	while (!entered.load()) std::this_thread::yield();
	assert(api->v2.retire(token)==OP_BUSY && !lifecycle::Enabled(OP_PROFILE_ENTRY));
	pauseInside=false;
	final.join();
	assert(api->v2.retire(token)==OP_DRAINED && begins==40001 && ends==begins && calls==begins);
	assert(slices==40001 && api->v2.retire(cpuToken)==OP_DRAINED);
	puts("PASS: CPU native begin/end flags and thread pairing");
	puts("PASS: actual invoke adapter, first depth 8, 40001 calls, 8 threads, generation and retire BUSY -> DRAINED");
}
