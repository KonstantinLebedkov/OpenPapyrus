#include "../../src/profile/Control.h"
#include "../../src/profile/StackAccess.h"
#include "../../src/profile/Checked.h"
#include "../../src/profile/Profiler.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <unordered_set>
#include <windows.h>
namespace control = OpenPapyrus::Control;
namespace lifecycle = OpenPapyrus::Lifecycle;
namespace REX::W32 { using ::GetCurrentThreadId; }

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
template <class T>
struct Field
{
	T value{};
	operator T() const { return value; }
	T get() const { return value; }
};
struct Variable { int type{}; int GetType() const { return type; } };
struct Function { int GetReturnType() const { return 0; } };
struct Stack;
struct Frame { Stack* parent{}; std::shared_ptr<Function> owningFunction{ std::make_shared<Function>() }; };
struct Stack
{
	enum class State { kWaitingOnLatentFunction, kRunning };
	uint32_t stackID{}, frames{ 1 };
	Frame* top{};
	Field<State> state;
	Field<unsigned> freezeState;
};
static control::WaitRegistry observedWaits;
struct VirtualMachine
{
	enum class FreezeState { kNotFrozen, kFrozen };
	Field<FreezeState> freezeState;
	mutable Lock runningStacksLock, frozenStacksLock;
	std::unordered_map<uint32_t, std::shared_ptr<Stack>> allRunningStacks, waitingLatentReturns;
	unsigned completed{};
	void ReturnFromLatent(uint32_t id, const Variable&)
	{
		control::Execution execution;
		assert(runningStacksLock.count && waitingLatentReturns.erase(id));
		observedWaits.Forget(id);
		allRunningStacks.at(id)->state.value = Stack::State::kRunning;
		++completed;
	}
};
#include "StackAdapter.inc"

static const OP_API_V3* api;
static VirtualMachine vm;
static OP_Wait current;
static uint32_t seen;
static Variable none;
static void Read(void*, const OP_StackView* rows, uint32_t count)
{
	seen = count;
	if (count) {
		current = rows[0].wait;
		assert(rows[0].stack && rows[0].top && rows[0].depth == 1);
		assert(api->visit_stacks(&vm, nullptr, 0, Read, nullptr) == OP_ACCESS_BUSY);
		if (current.serial) {
			assert(api->return_latent(&vm, &current, &none) == OP_ACCESS_BUSY);
		}
	}
}

int main()
{
	api = reinterpret_cast<const OP_API_V3*>(GetOpenPapyrusAPI(3));
	OpenPapyrus::Profile::SetVM(&vm);
	Install();
	auto all = [] { return api->visit_stacks(&vm, nullptr, 0, Read, nullptr); };
	assert(all() == OP_ACCESS_INVALID);
	OP_Listener l{ sizeof(l), OP_TERMINAL, nullptr, nullptr, [](void*, const OP_End*, uint64_t) {} };
	const auto sub = api->v2.listen(&l);
	assert(sub && all() == OP_ACCESS_OK && !seen);
	auto stack = std::make_shared<Stack>();
	Frame frame{ stack.get() };
	stack->top = &frame;
	stack->stackID = 9;
	vm.allRunningStacks[9] = vm.waitingLatentReturns[9] = stack;
	assert(all() == OP_ACCESS_OK && seen == 1 && current.serial);
	const auto first = current;
	auto one = [&](OP_Ticket t) { return api->visit_stacks(&vm, &t, 1, Read, nullptr); };
	assert(one(first.ticket) == OP_ACCESS_OK && current.serial == first.serial);
	auto bad = current.ticket;
	++bad.lifetime;
	assert(one(bad) == OP_ACCESS_INVALID);
	assert(api->visit_stacks(&vm, nullptr, 1, Read, nullptr) == OP_ACCESS_INVALID);
	assert(api->visit_stacks(&vm, &bad, 0, Read, nullptr) == OP_ACCESS_INVALID);
	assert(api->visit_stacks(stack.get(), nullptr, 0, Read, nullptr) == OP_ACCESS_INVALID);
	auto other = std::make_shared<Stack>();
	other->stackID = 10;
	other->state.value = Stack::State::kRunning;
	Frame second{ other.get() };
	other->top = &second;
	vm.allRunningStacks[10] = other;
	OP_Ticket group[]{ first.ticket, first.ticket };
	assert(api->visit_stacks(&vm, group, 2, Read, nullptr) == OP_ACCESS_INVALID);
	assert(lifecycle::Identify(other.get(), 10, group + 1));
	assert(api->visit_stacks(&vm, group, 2, Read, nullptr) == OP_ACCESS_OK && seen == 2);
	group[1].lifetime++;
	seen = 0;
	assert(api->visit_stacks(&vm, group, 2, Read, nullptr) == OP_ACCESS_INVALID && !seen);
	auto complete = [&](const OP_Wait& w) { return api->return_latent(&vm, &w, &none); };
	{
		control::Execution e;
		assert(all() == OP_ACCESS_BUSY);
		std::thread t([&] { assert(all() == OP_ACCESS_BUSY && complete(first) == OP_ACCESS_BUSY); });
		t.join();
		OP_Controller hooks{ sizeof(OP_Controller), OP_SAVE_READY | OP_LOAD_READY, nullptr,
			[](void*, const OP_Site* site, OP_Choice*) -> uint32_t {
				assert(control::atCheckpoint && site->vm == &vm);
				assert(api->visit_stacks(&vm, nullptr, 0, Read, nullptr) == OP_ACCESS_OK && seen == 1);
				assert(api->return_latent(&vm, &current, &none) == OP_ACCESS_BUSY);
				return site->point == OP_SAVE_READY ? OP_DENY_SAVE : OP_PASS;
			}, [](void*, uint64_t, uint32_t outcome, int32_t, const OP_Site*) -> uint32_t {
				assert(outcome == OP_COMMIT);
				return OP_CONTINUE;
			} };
		const auto hook = api->control(&hooks);
		assert(hook && !Checkpoint(&vm, OP_SAVE_READY) && !control::atCheckpoint);
		seen = 0;
		assert(Checkpoint(&vm, OP_LOAD_READY) && seen == 1 && !control::atCheckpoint);
		assert(api->release_control(hook) == OP_DRAINED);
	}
	{
		std::atomic<bool> starting{}, entered{};
		std::thread worker;
		{
			control::Inspection reader;
			assert(reader.held);
			worker = std::thread([&] {
				starting = true;
				control::Execution exec;
				entered = true;
			});
			while (!starting.load()) {
				std::this_thread::yield();
			}
			assert(!entered.load());
		}
		worker.join();
		assert(entered.load() && control::activePaths == 0);
	}
	{
		control::TryGuard held(vm.runningStacksLock, GetCurrentThreadId());
		assert(all() == OP_ACCESS_BUSY && complete(first) == OP_ACCESS_BUSY);
	}
	vm.freezeState.value = VirtualMachine::FreezeState::kFrozen;
	assert(complete(first) == OP_ACCESS_BUSY);
	vm.freezeState.value = VirtualMachine::FreezeState::kNotFrozen;
	Variable wrong{ 1 };
	assert(api->return_latent(&vm, &first, &wrong) == OP_ACCESS_INVALID);
	auto altered = first;
	++altered.function_identity;
	assert(complete(altered) == OP_ACCESS_INVALID);
	assert(complete(first) == OP_ACCESS_OK && complete(first) == OP_ACCESS_INVALID && vm.completed == 1);
	assert(one(first.ticket) == OP_ACCESS_OK && !current.serial);
	vm.waitingLatentReturns[9] = stack;
	stack->state.value = Stack::State::kWaitingOnLatentFunction;
	assert(all() == OP_ACCESS_OK && current.serial != first.serial && complete(first) == OP_ACCESS_INVALID);
	lifecycle::Advance();
	assert(complete(current) == OP_ACCESS_INVALID && one(first.ticket) == OP_ACCESS_INVALID);
	for (unsigned i = 0; i < 500; ++i) {
		vm.waitingLatentReturns[9] = stack;
		stack->state.value = Stack::State::kWaitingOnLatentFunction;
		assert(all() == OP_ACCESS_OK);
		std::thread a([&] { complete(current); });
		complete(current);
		a.join();
		assert(vm.completed == i + 2);
	}
	assert(api->v2.retire(sub) == OP_DRAINED);
	std::puts("PASS: production stack adapters, group rejection, checkpoint, freeze, ABA and 500 competing returns");
}
