#include "../../src/profile/Control.h"
#include <cassert>
#include "../../src/profile/EventAccess.h"
#include <map>
#include "../../src/profile/Checked.h"
#include <thread>
#include <cstdio>

using namespace OpenPapyrus;
static const OP_API_V3* api;
struct Context
{
	uint32_t action{};
	std::atomic<unsigned> calls{}, ends{};
	uint64_t retire{};
	uint32_t last{}, kind{}, count{};
};

static uint32_t Select(void* ptr, const OP_Site* site, OP_Choice* out)
{
	auto& c = *static_cast<Context*>(ptr);
	assert(site->ticket.generation && !out->cookie);
	++c.calls;
	out->cookie = 42;
	if (c.retire) {
		assert(api->release_control(c.retire) == OP_BUSY);
	}
	if (c.action == OP_REDIRECT) {
		out->receiver = ptr;
		out->target_kind = c.kind;
		out->count = c.count;
		out->args = ptr;
	}
	return c.action;
}

static uint32_t End(void* ptr, uint64_t cookie, uint32_t outcome, int32_t result, const OP_Site* caller)
{
	auto& c = *static_cast<Context*>(ptr);
	assert(cookie == 42);
	++c.ends;
	if (c.action != OP_TRACK) {
		c.last = outcome;
	}
	if (caller) {
		assert(result == OP_ASSIGNED && caller->point == OP_COMPLETE_CALL);
		return OP_EXIT_VOID;
	}
	return OP_CONTINUE;
}

static uint64_t Add(Context& c)
{
	const OP_Controller data{ sizeof(OP_Controller), OP_POINTS, &c, Select, End };
	const auto id = api->control(&data);
	assert(id);
	return id;
}

enum class OpCode
{
	kNOP,
	kIADD,
	kFADD,
	kISUB,
	kFSUB,
	kIMUL,
	kFMUL,
	kIDIV,
	kFDIV,
	kIMOD,
	kNOT,
	kINEG,
	kFNEG,
	kASSIGN,
	kCAST,
	kCMP_EQ,
	kCMP_LT,
	kCMP_LTE,
	kCMP_GT,
	kCMP_GTE,
	kJMP,
	kJMPT,
	kJMPF,
	kCALLMETHOD,
	kCALLPARENT,
	kCALLSTATIC,
	kRETURN,
	kSTRCAT,
	kPROPGET,
	kPROPSET,
	kARRAY_CREATE,
	kARRAY_LENGTH,
	kARRAY_GETELEMENT,
	kARRAY_SETELEMENT,
	kARRAY_FINDELEMENT,
	kARRAY_RFINDELEMENT
};
struct TestLock
{
	volatile long owner{}, count{};
	void Unlock() { assert(count == 1 && owner == 17); owner = 0; count = 0; }
};
struct Reader
{
	const uint64_t* data;
	unsigned index{};
	uint64_t readRawBits(uint32_t width)
	{
		assert(width == data[index]);
		index += 2;
		return data[index-1];
	}
};

static void Checked()
{
	struct Object {
		std::atomic<uintptr_t> owningStack{};
		bool initialized{ true }, constructed{ true }, valid{ true };
		void UnlockPendingReset() { assert(owningStack.exchange(0) == 1); }
	} first, second;
	void* objects[]{ &first, &second };
	int visits = 0;
	auto visit = [&] {
		assert(first.owningStack == 1 && second.owningStack == 1);
		++visits;
	};
	second.owningStack = 42;
	assert(!Control::VisitGroup<Object>(objects, 2, visit) && !first.owningStack && second.owningStack == 42);
	second.owningStack = 0;
	second.initialized = false;
	assert(!Control::VisitGroup<Object>(objects, 2, visit) && !first.owningStack && !second.owningStack);
	second.initialized = true;
	assert(Control::VisitGroup<Object>(objects, 2, visit) && !first.owningStack && !second.owningStack && visits == 1);
	objects[1] = &first;
	assert(!Control::VisitGroup<Object>(objects, 2, visit) && !first.owningStack && visits == 1);
	TestLock lock;
	{
		Control::TryGuard one(lock, 17);
		Control::TryGuard other(lock, 42);
		assert(one && !other && lock.owner == 17);
	}
	assert(!lock.owner && !lock.count);
	using Op = OpCode;
	const auto ret = static_cast<uint32_t>(Op::kRETURN);
	const uint64_t bits[]{ 6, static_cast<uint32_t>(Op::kASSIGN), 3,6, 4,0, 3,3, 6,0, 9,256, 6,ret, 3,0 };
	const auto test = [&](uint32_t target, uint32_t limit, uint32_t op) {
		return Control::Forward<Op>(Reader{bits}, 0, limit, target, op, 4, 6, 12);
	};
	assert(test(31, 40, ret));
	assert(!test(31, 39, ret) && !test(30, 40, ret) && !test(0, 40, ret));
	assert(!test(31, 40, 1) && !test(31, 31, ret));
}

static void Resume()
{
	using Op = OpCode;
	constexpr auto assign = static_cast<uint32_t>(Op::kASSIGN);
	constexpr auto ret = static_cast<uint32_t>(Op::kRETURN);
	for (const auto call : { Op::kCALLSTATIC, Op::kCALLMETHOD, Op::kCALLPARENT }) {
		for (auto write : { OP_ASSIGNED, OP_NO_DESTINATION, OP_VOID_SLOT }) {
			assert(Control::ResumeFlags(call, write, false, false, true) == (OP_CAN_EXIT | OP_CAN_FORWARD));
			assert(Control::ResumeFlags(call, write, true, true, true) == OP_CALL_FAILED);
		}
		assert(!Control::ResumeFlags(call, OP_BAD_CALL, false, true, true));
		assert(!Control::ResumeFlags(call, OP_WRITE_FAILED, false, true, true));
		assert(Control::ResumeFlags(call, OP_ASSIGNED, false, true, false) == (OP_CAN_EXIT | OP_CAN_EXIT_VOID));
	}
	assert(!Control::ResumeFlags(Op::kPROPSET, OP_NO_DESTINATION, false, false, true));
	assert(!Control::ResumeFlags(Op::kPROPGET, OP_VOID_SLOT, false, false, true));
	assert(Control::ResumeFlags(Op::kPROPGET, OP_ASSIGNED, false, true, true) == (OP_CAN_EXIT_VOID | OP_CAN_FORWARD));
	// NOP, RETURN None, NOP, ASSIGN member[2] false.
	const uint64_t code[]{ 6,0, 6,ret, 3,0, 6,0, 6,assign, 3,7, 6,2, 3,5, 1,0 };
	auto test = [&](uint32_t limit, uint32_t target, uint32_t expected, bool enabled) {
		return Control::Forward<Op>(Reader{code}, 0, limit, target, expected, 4, 6, 12, enabled);
	};
	assert(test(40, 21, assign, true));
	assert(!test(39, 21, assign, true) && !test(40, 21, assign, false));
	assert(!test(40, 21, ret, true) && !test(40, 20, assign, true));
	const uint64_t none[]{ 6,0, 6,assign, 3,6, 4,0, 3,5, 1,0 };
	assert(!Control::Forward<Op>(Reader{none}, 0, 23, 6, assign, 4, 6, 12, true));
	const uint64_t two[]{ 6,ret, 3,0, 6,ret, 3,0, 6,assign, 3,6, 4,0, 3,5, 1,0 };
	assert(!Control::Forward<Op>(Reader{two}, 0, 35, 18, assign, 4, 6, 12, true));
	const uint64_t literal[]{ 6,ret, 3,0, 6,assign, 3,5 };
	assert(!Control::Forward<Op>(Reader{literal}, 0, 26, 9, assign, 4, 6, 12, true));
	std::puts("PASS: resume flags, failed calls, void returns, checked ASSIGN, NOP, offsets and truncation");
}

static void Origins()
{
	using Scope = Control::EventScope;
	int vm{}, obj{}, callback{};
	auto take = [&] { return Scope::Take(&vm, &obj, &callback); };
	assert(!take().pc);
	{
		Scope send(0x1234, 900);
		for (int i = 0; i < 2; ++i) {
			Scope::Link pending(send, &vm, &obj, &callback);
			std::thread worker([&] { assert(!take().pc); });
			worker.join();
			const auto direct = take();
			assert(direct.pc == 0x1234 && direct.handle == 900);
			Scope dispatch;
			assert(!take().pc);
			Scope nested(0x4567, 901);
			Scope::Link nestedLink(nested, &vm, &obj, &callback);
			const auto inner = take();
			assert(!inner.pc && !inner.handle);
		}
		Scope::Link wrong(send, &vm, &obj, &callback);
		assert(!Scope::Take(&vm, &obj, &obj).pc && !take().pc);
	}
	try {
		Scope broadcast;
		Scope nested(7, 88);
		Scope::Link link(nested, &vm, &obj, &callback);
		assert(!take().pc);
		throw 1;
	} catch (int) {}
	Scope restored(9, 10);
	Scope::Link link(restored, &vm, &obj, &callback);
	assert(take().pc == 9);
}

static void Bindings()
{
	struct Object {
		uint64_t handle{};
		uint64_t GetHandle() const { return handle; }
		bool valid{};
	};
	struct Policy {
		int refs{};
		uint64_t EmptyHandle() const { return 999; }
		void PersistHandle(uint64_t h) { assert(h == 42); ++refs; }
		void ReleaseHandle(uint64_t h) { assert(h == 42); --refs; }
	} policy;
	struct Ref {
		Object* object;
		explicit Ref(Object* ptr) : object(ptr) {}
		Object* get() const { return object; }
		Object* operator->() const { return object; }
		explicit operator bool() const { return object != nullptr; }
	};
	Object attached{42, true}, detached{999, false};
	std::map<uint64_t, std::vector<Ref>> map;
	map[42].emplace_back(&attached);
	map[42].emplace_back(nullptr);
	std::vector<Ref> cleanup{ Ref(&detached), Ref(nullptr) };
	for (uint32_t mask : { 1u, 2u, 3u }) {
		Control::BindingSnapshot<Ref, Policy> view(&policy);
		view.Capture(mask, map, cleanup);
		assert(view.rows.size() == (mask == 3 ? 2u : 1u));
		assert(view.retained.size() == view.rows.size());
		assert(policy.refs == int(mask & 1));
		if (mask & 1) {
			assert(view.rows.front().object == &attached && view.rows.front().source == OP_ATTACHED && view.rows.front().handle == 42);
		}
		if (mask & 2) {
			assert(view.rows.back().object == &detached && view.rows.back().source == OP_CLEANUP && view.rows.back().handle == 999);
		}
	}
	assert(policy.refs == 0);
	std::puts("PASS: direct origin, nesting, packing, broadcast, wrong slots, TLS isolation, unwind, binding sources and handle balance");
}

int main()
{
	Checked();
	Resume();
	Origins();
	Bindings();
	api = reinterpret_cast<const OP_API_V3*>(GetOpenPapyrusAPI(3));
	assert(api && api->v2.base.size == sizeof(*api) && GetOpenPapyrusAPI(2)->size == 80);
	assert(!api->control(nullptr) && !api->visit_idle(nullptr, nullptr, nullptr, nullptr));
	OP_Controller bad{ sizeof(OP_Controller)-1, OP_CODE, nullptr, Select, End };
	assert(!api->control(&bad));
	++bad.size;
	bad.points = OP_POINTS + 1;
	assert(!api->control(&bad));
	Context ready{};
	const auto handle = Add(ready);
	OP_Site checkpoint{};
	checkpoint.point = OP_LOAD_READY;
	ready.action = OP_DENY_SAVE;
	{
		Control::Decision d;
		assert(d.Select(checkpoint) == OP_PASS && ready.calls == 1 && ready.ends == 0);
	}
	checkpoint.point = OP_SAVE_READY;
	{
		Control::Decision d;
		assert(d.Select(checkpoint) == OP_DENY_SAVE);
		d.Settle(OP_COMMIT);
		assert(ready.calls == 2 && ready.ends == 1);
	}
	assert(api->release_control(handle) == OP_DRAINED);
	bool delivered = false;
	OP_Listener listener{ sizeof(OP_Listener), OP_BIND, &delivered,
		[](void*, const OP_Begin* start) -> uint64_t {
			assert(start->boundary.operation == OP_BIND);
			return reinterpret_cast<const OP_ScopeBegin*>(start)->handle;
		},
		[](void* ctx, const OP_End* end, uint64_t cookie) {
			assert(end->status == OP_OK && cookie == 99);
			*static_cast<bool*>(ctx) = true;
		} };
	assert(!reinterpret_cast<const OP_API_V2*>(GetOpenPapyrusAPI(2))->listen(&listener));
	auto subscription = api->v2.listen(&listener);
	assert(subscription);
	{
		Lifecycle::Dispatch dispatch;
		dispatch.Start(OP_BIND, &delivered, nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr, 99);
	}
	assert(delivered && api->v2.retire(subscription) == OP_DRAINED);
	Context first{ OP_PASS }, second{ OP_REDIRECT }, third{ OP_TRACK };
	const auto a = Add(first);
	const auto b = Add(second);
	const auto c = Add(third);
	OP_Site site{};
	site.point = OP_CODE;
	site.kind = OP_MEMBER;
	{
		Control::Decision d;
		assert(d.Select(site) == OP_REDIRECT && !third.calls);
		assert(d.choice.receiver == &second);
		d.Settle(OP_COMMIT);
		d.Settle(OP_ROLLBACK);
	}
	assert(second.ends == 1 && second.last == OP_COMMIT && !first.ends);
	try {
		Control::Decision d;
		assert(d.Select(site) == OP_REDIRECT);
		throw 1;
	} catch (int) {
		assert(second.last == OP_UNWIND && second.ends == 2);
	}
	site.kind = OP_STATIC;
	{
		Control::Decision d;
		assert(d.Select(site) == OP_PASS && second.last == OP_ROLLBACK);
	}
	for (auto kind : { OP_MEMBER, OP_GETTER, OP_SETTER }) {
		Control::Decision redirect;
		second.kind = kind;
		second.count = kind == OP_SETTER ? 1 : 0;
		assert(redirect.Select(site) == OP_REDIRECT);
		redirect.Settle(OP_COMMIT);
	}
	{
		Control::Decision invalid;
		second.count = 0;
		assert(invalid.Select(site) == OP_PASS && second.last == OP_ROLLBACK);
	}
	site.point = OP_RAW;
	second.action = OP_HANDLE;
	{
		Control::Decision d;
		assert(d.Select(site, &site) == OP_HANDLE && d.choice.output == &site);
		d.Settle(OP_COMMIT);
	}
	second.action = OP_FAIL_CALL;
	{
		Control::Decision d;
		assert(d.Select(site) == OP_FAIL_CALL);
		d.Settle(OP_ABORTED);
		assert(second.last == OP_ABORTED);
	}
	site.point = OP_RECEIVER;
	second.action = OP_SKIP;
	site.callback = &site;
	{
		Control::Decision d;
		assert(d.Select(site) == OP_PASS && second.last == OP_ROLLBACK);
	}
	site.callback = nullptr;
	{
		Control::Decision d;
		assert(d.Select(site) == OP_SKIP);
		d.Settle(OP_COMMIT);
	}
	site.point = OP_SAVE_CHECK;
	second.action = OP_DENY_SAVE;
	{
		Control::Decision d;
		assert(d.Select(site) == OP_DENY_SAVE);
	}
	site.point = OP_BEFORE_NATIVE;
	second.action = OP_HOLD;
	{
		Control::Decision d;
		assert(d.Select(site) == OP_HOLD);
	}
	assert(second.last == OP_ROLLBACK);
	second.action = OP_REPLAY_VOID;
	second.retire = b;
	{
		Control::Decision d;
		assert(d.Select(site) == OP_REPLAY_VOID);
		assert(api->release_control(b) == OP_BUSY);
		d.Settle(OP_COMMIT, 0);
	}
	assert(api->release_control(b) == OP_DRAINED && second.calls == second.ends);
	assert(api->release_control(a) == OP_DRAINED);
	site.point = OP_COMPLETE_CALL;
	{
		Control::Decision d;
		assert(d.Select(site) == OP_TRACK);
		assert(d.Settle(OP_COMMIT, OP_ASSIGNED, &site) == OP_EXIT_VOID);
	}
	std::array<std::thread, 8> workers;
	for (auto& t : workers) {
		t = std::thread([] {
			for (int i = 0; i < 2000; ++i) {
				OP_Site s{};
				s.point = OP_CODE;
				Control::Decision d;
				assert(d.Select(s) == OP_TRACK);
				if (i % 2) {
					d.Settle(OP_COMMIT);
				}
			}
		});
	}
	for (auto& t : workers) {
		t.join();
	}
	assert(third.calls == 16001 && third.ends == 16001);
	assert(api->release_control(c) == OP_DRAINED && !Control::Enabled(OP_POINTS));
	std::puts("PASS: control arbitration, outcomes, unwind, self-retire, receiver guard and 16000 concurrent selections");
}
