#include "../../src/profile/Lifecycle.h"
#include <cassert>
#include <cstdio>
#include <stdexcept>
#include <thread>
#include <windows.h>

using namespace OpenPapyrus::Lifecycle;
static const OP_API_V2* api;
static int vm, stack, object, frame;
static bool locked;
static uint64_t before, after, terminal, token;
static OP_End last;
static OP_Ticket held;
static uint32_t Resolve(const void* instance, const void* ptr, uint32_t id, OP_Ticket* ticket)
{
	return instance == &vm && ptr == &stack && id == 17 ? Identify(ptr, id, ticket) : 0;
}

static uint64_t Begin(void*, const OP_Begin* e)
{
	const auto& b = e->boundary;
	assert(b.thread_id == GetCurrentThreadId() && b.vm == &vm && b.work_id);
	if (b.operation == OP_PROCESS) {
		assert(e->self == &object && e->frame == &frame);
		assert(b.ticket.stack_id == 17 && b.ticket.lifetime == held.lifetime);
	}
	++before;
	return b.work_id + 77;
}

static void End(void*, const OP_End* e, uint64_t cookie)
{
	const auto& b = e->boundary;
	assert(b.thread_id == GetCurrentThreadId());
	if (b.operation == OP_TERMINAL) {
		assert(!locked && !cookie);
		assert(b.ticket.stack_id == 17 && b.stack_identity == reinterpret_cast<uintptr_t>(&stack));
		++terminal;
	} else {
		assert(cookie == b.work_id + 77);
		++after;
	}
	last = *e;
}

static void Remove(uint32_t status)
{
	Removals block;
	locked = true;
	block.Capture(&vm, &stack, 17, 0, OP_STACK_FINISHED | OP_STACK_EMPTY, status);
	locked = false;
}

struct Stats
{
	std::atomic<unsigned> entered{}, exited{}, removed{};
};

int main()
{
	api = reinterpret_cast<const OP_API_V2*>(GetOpenPapyrusAPI(OP_ABI_V2));
	assert(api && api->base.size == sizeof(*api) && GetOpenPapyrusAPI(1)->size == sizeof(OP_API));
	assert(!api->listen(nullptr) && !api->retire(0));
	OP_Listener l{ sizeof(OP_Listener), OP_OPERATIONS, nullptr, Begin, End };
	auto bad = l;
	bad.size--;
	assert(!api->listen(&bad));
	bad = l;
	bad.begin = nullptr;
	assert(!api->listen(&bad));
	SetResolver(Resolve);
	assert(!api->stack_ticket(&vm, &stack, 17, &held));
	token = api->listen(&l);
	assert(token && !api->stack_ticket(&vm, &object, 17, &held));
	assert(!api->stack_ticket(&vm, &stack, 18, &held));
	assert(api->stack_ticket(&vm, &stack, 17, &held) && held.lifetime);
	const auto first = held;
	try {
		Dispatch slice;
		slice.Start(OP_PROCESS, &vm, &stack, 17, 1, &object, &frame);
		Dispatch call;
		call.Start(OP_NATIVE_CALL, &vm, &stack, 17, 2);
		call.Finish(OP_FAILED, 3);
		assert(last.result == 3 && last.status == OP_FAILED);
		throw std::runtime_error("unwind");
	} catch (const std::runtime_error&) {}
	assert(before == 2 && after == 2 && last.status == OP_EXCEPTION);
	{
		Removals outerScope;
		Remove(OP_REMOVED);
		assert(!terminal);
		assert(api->stack_ticket(&vm, &stack, 17, &held));
		assert(held.lifetime != first.lifetime);
	}
	assert(terminal == 1 && last.status == OP_REMOVED && last.boundary.ticket.lifetime == first.lifetime);
	assert(last.boundary.flags == (OP_STACK_FINISHED | OP_STACK_EMPTY));
	{
		Dispatch save;
		save.Start(OP_SAVE, &vm);
		save.Finish(OP_FAILED, 0);
		assert(last.status == OP_FAILED && !last.result);
	}
	{
		Dispatch load;
		load.Start(OP_LOAD, &vm);
		load.Finish(OP_OK, 1, OP_LOAD_FLAGS_VALID | OP_LOAD_OK);
		assert(last.boundary.flags & OP_LOAD_OK);
	}
	auto gen = Generation();
	{
		Dispatch drop;
		drop.Start(OP_DROP, &vm);
		Removals outerScope;
		Remove(OP_INVALIDATED);
		Advance();
	}
	assert(terminal == 2 && last.boundary.operation == OP_DROP);
	assert(last.boundary.ticket.generation == gen && last.current_generation != gen);
	assert(api->stack_ticket(&vm, &stack, 17, &held));
	assert(held.generation != first.generation);
	{
		Dispatch slice;
		slice.Start(OP_PROCESS, &vm, &stack, 17, 1, &object, &frame);
		assert(api->retire(token) == OP_BUSY);
		assert(!Enabled());
	}
	assert(before == after && api->retire(token) == OP_DRAINED && !api->retire(token));
	// A listener retired during begin must still receive the matching end.
	OP_Listener selfRetiring{ sizeof(OP_Listener), OP_PROCESS, nullptr,
		[](void*, const OP_Begin* e) -> uint64_t {
			assert(api->retire(token) == OP_BUSY);
			++before;
			return e->boundary.work_id + 77;
		}, End };
	token = api->listen(&selfRetiring);
	assert(token);
	{
		Dispatch concurrent;
		concurrent.Start(OP_PROCESS, &vm, &stack, 17, 1, &object, &frame);
	}
	assert(api->retire(token) == OP_DRAINED && before == after);
	// No extra slots, no surprises when the last lease outlives the listener.
	OP_Listener onlyEnd{ sizeof(OP_Listener), OP_TERMINAL, nullptr, nullptr, End };
	uint64_t slots[32];
	for (auto& slot : slots) {
		slot = api->listen(&onlyEnd);
		assert(slot);
	}
	assert(!api->listen(&onlyEnd));
	{
		Removals barrier;
		Remove(OP_DISCARDED);
		for (auto slot : slots) {
			assert(api->retire(slot) == OP_BUSY);
		}
		assert(!api->listen(&onlyEnd));
	}
	assert(terminal == 34);
	for (auto slot : slots) {
		assert(api->retire(slot) == OP_DRAINED);
	}
	Stats stats;
	OP_Listener stress{ sizeof(OP_Listener), OP_PROCESS | OP_TERMINAL, &stats,
		[](void* ctx, const OP_Begin* e) -> uint64_t {
			++static_cast<Stats*>(ctx)->entered;
			return e->boundary.ticket.lifetime;
		},
		[](void* ctx, const OP_End* e, uint64_t cookie) {
			auto& s = *static_cast<Stats*>(ctx);
			assert(e->boundary.thread_id == GetCurrentThreadId());
			if (e->boundary.operation == OP_TERMINAL) {
				assert(!cookie && e->status == OP_DISCARDED);
				++s.removed;
			} else {
				assert(cookie && cookie == e->boundary.ticket.lifetime);
				++s.exited;
			}
		} };
	const auto stable = api->listen(&stress);
	std::vector<std::thread> workers;
	for (uint32_t i = 0; i < 8; ++i) {
		workers.emplace_back([i] {
			int local{};
			for (int j = 0; j < 2000; ++j) {
				Dispatch slice;
				slice.Start(OP_PROCESS, &vm, &local, i, 1);
				Removals batch;
				batch.Capture(&vm, &local, i, 1, 0, OP_DISCARDED);
			}
		});
	}
	Stats churn;
	stress.context = &churn;
	for (int i = 0; i < 500; ++i) {
		auto lease = api->listen(&stress);
		assert(lease);
		while (api->retire(lease) == OP_BUSY) {
			std::this_thread::yield();
		}
	}
	for (auto& t : workers) {
		t.join();
	}
	assert(api->retire(stable) == OP_DRAINED && !Enabled());
	assert(stats.entered == 16000 && stats.exited == 16000 && stats.removed == 16000);
	assert(churn.entered == churn.exited);
	std::puts("PASS: live tickets, reuse, deferred removal, reset, failure, unwind, draining, 16000 pairs and 16000 removals");
}
