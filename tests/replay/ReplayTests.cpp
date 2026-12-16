#include "../../include/OpenPapyrusAPI.h"
#include "../../include/OpenPapyrusNative.h"
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>
using namespace OpenPapyrus::Native;
using Game = BSScript::NativeFunction1<TESForm,void,float>;
using Raw=RE::BSScript::TypeInfo::RawType;
struct Root {virtual ~Root()=default;};
struct Secondary : Root, Base {};
struct Variable { int value{}; };
struct Frame { std::shared_ptr<Function> owningFunction; };
struct Stack { Frame* top; Variable returnValue; };
struct Gate {
	OP_Choice choice{};
	unsigned outcome{};
	void Settle(unsigned status,int = -1){assert(!outcome);outcome=status;}
};
namespace simulation {
struct IFunction {enum class CallResult {kCompleted=0,kFailedRetry=3,kFailedAbort=4};};
static IFunction::CallResult attempt(Function* fn,Frame* frame,Stack* stack,Gate& gate,unsigned action) {
#include "Replay.inc"
	return IFunction::CallResult::kCompleted;
}
}
static void check(Function* fn,bool ok,int raw=0,bool stale=false,bool replaced=false){
	Base foreign;
	Frame original{std::shared_ptr<Function>(replaced ? &foreign : fn,[](Function*){})};
	Stack storage{stale?nullptr:&original,{23}};
	Gate gate;
	gate.choice.native_result=raw;
	auto result=simulation::attempt(fn,&original,&storage,gate,OP_REPLAY_VOID);
	assert(gate.outcome==static_cast<unsigned>(ok?OP_COMMIT:OP_ABORTED));
	assert(static_cast<int>(result)==(ok?raw:4));
	assert(storage.returnValue.value==(ok?0:23));
}
int main(){
	auto api=reinterpret_cast<const OP_API_V3*>(GetOpenPapyrusAPI(3));
	assert(api && api->v2.base.size==216 && (api->v2.base.capabilities&OP_CAP_CHECKED_REPLAY));
	auto ask=api->can_replay_void;
	assert(ask && !ask(nullptr));
	Game game;
	Base lib;
	NativeFunctionBase global;
	Function other;
	Secondary adjusted;
	auto engine=reinterpret_cast<Function*>(&game);
	assert(!dynamic_cast<Base*>(engine));
	assert((void*)CheckedBase(engine)==(void*)&game && CheckedBase(&lib)==&lib);
	assert(!CheckedBase(static_cast<Base*>(&adjusted)));
	assert(!ask(&global) && !ask(&other));
	check(reinterpret_cast<Function*>(&global),false);
	check(&other,false);
	for(auto f:{static_cast<Function*>(&lib),engine}){
		assert(ask(f)==1);
		Gate held; assert(simulation::attempt(f,nullptr,nullptr,held,OP_HOLD)==simulation::IFunction::CallResult::kFailedRetry && held.outcome==OP_ROLLBACK); check(f,true);check(f,true,4);check(f,false,3);check(f,false,1);
		check(f,false,0,true);check(f,false,0,false,true);
		auto native=CheckedBase(f);
		native->latent=true;
		assert(CheckedBase(f) && !ask(f));check(f,false);
		native->latent=false;
		f->result=Raw::kInt;
		assert(CheckedBase(f) && !ask(f));check(f,false);
		f->result=Raw::kNone;f->native=false;
		assert(!CheckedBase(f) && !ask(f));check(f,false);
		f->native=true;
	}
	std::vector<std::thread> pool;
	for(unsigned t=0;t<8;t++)pool.emplace_back([&]{
		for(int i=0;i<1000;++i)assert(ask(engine)&&ask(&lib)&&!ask(&global)&&!ask(&other));
	});
	for(auto& worker:pool)worker.join();
	puts("PASS: MSVC engine and RE hierarchies, global/unknown/adjusted rejection, native/latent/void, actual replay branch, stale frame, 32000 concurrent checks");
}
