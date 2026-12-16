#include "../../src/profile/Lifecycle.h"
#include <windows.h>
#include <cassert>
#include <cstdio>
#include <string>
#include <thread>
using namespace std;
namespace OpenPapyrus::Control { struct Execution{}; }
struct TLSTaskFlagGuard{enum {unk15}; TLSTaskFlagGuard(int){}};
struct Function {string name; const auto& GetName() const{return name;} string GetObjectTypeName(){return "Probe";}};
struct Variable { bool IsObject(){return false;} shared_ptr<int> GetObject(){return {};} void SetNone(){} };
struct Frame {shared_ptr<Function> owningFunction; Variable self; unsigned instructionPointer{};};
namespace RE::BSScript {struct Stack {
 enum class FreezeState{kUnfrozen,kFreezing}; enum class StackType{kNormal};
 Frame* top{}; unsigned stackID=1,frames=1; FreezeState freezeState{}; StackType stackType{};
 void* callback{}; Variable returnValue;
};}
using RE::BSScript::Stack;
template<class T>struct BSTSmartPointer {T* p;BSTSmartPointer(T* v):p(v){} template<class X> BSTSmartPointer(BSTSmartPointer<X> v):p(v.p){}};
struct IFuncCallQuery{};
struct BSBitReader{void* x; unsigned i; unsigned getBitPosition(void*){return i*6;} unsigned readRawBits(int); void seek(void*,unsigned n){i=n/6;}};
#include "Opcodes.inc"
static vector<OpCode> code;
unsigned BSBitReader::readRawBits(int){return unsigned(code.at(i++));}
struct ErrorLogger{enum class Severity{kError};};
namespace ByteCode{struct Argument{bool ReadFromBitStream(BSBitReader&,int,int){return true;}};}
namespace stl {[[noreturn]] void report_and_fail(const char*){abort();}}
static bool running;
static vector<string> trace;
static Frame root{make_shared<Function>("Root")},leaf{make_shared<Function>("Leaf")};
struct VirtualMachine {
 enum class FunctionCallStatus{kRunning,kComplete,kStalled};
 FunctionCallStatus state{};
 void FreezeStack(auto){assert(!running);trace.emplace_back("freeze");}
 void PushTask(auto){assert(!running);trace.emplace_back("requeue");}
 void QueueReturn(auto){assert(!running);trace.emplace_back("queue");}
 auto AttemptFunctionCall(BSTSmartPointer<Stack> s,auto,bool){
    assert(!running);
    if(state==FunctionCallStatus::kRunning){s.p->top=&leaf;s.p->frames=2;}
    return state;
 }
 bool AttemptFunctionReturn(BSTSmartPointer<Stack> s,bool,bool){
    assert(!running);
    if(s.p->frames==2){s.p->top=&root;s.p->frames=1;return true;}
    return false;
 }
};
struct CpuInterval;
struct CodeTasklet:IFuncCallQuery {
 Stack* stack; VirtualMachine* vm; Frame* topFrame{};
 enum class ResumeReason{kInitialStart,kFunctionCall,kRetryInstruction,kNotResumingNoIncrement,kFunctionReturn,kNotResuming};
 ResumeReason resumeReason{};
 unsigned instructionDataBitCount=10000,localVarBitCount{},memberVarBitCount{};
 void* instructionDataStart{}; void* errorLogger{};bool callFailed{};
 static constexpr unsigned MAX_INSTRUCTIONS_PER_PROCESS=100;
 void SetupFromStack(BSBitReader&){topFrame=stack->top;}
 void CompleteFunctionCall(BSBitReader&){assert(running);}
 void FormatAndPostError(auto...){abort();}
 bool ConvertArgumentToVariable(auto&,...){return true;}
 void Process();
 bool HandleCALL(BSBitReader&,CpuInterval&);
 bool HandleRETURN(BSBitReader&,CpuInterval&);
 bool ReturnValueAndResumeCaller(const Variable&,BSBitReader&,CpuInterval&);
};
#include "ByteAdapter.inc"
int main(){
 auto api=reinterpret_cast<const OP_API_V3*>(GetOpenPapyrusAPI(3));
 OP_Listener listener{sizeof(OP_Listener),OP_CPU_SLICE,nullptr,
    [](void*,const OP_Begin* e)->uint64_t{assert(!running && !e->boundary.flags && e->frame);running=true;trace.emplace_back(e->function);return e->boundary.work_id;},
    [](void*,const OP_End* e,uint64_t c){assert(running && c==e->boundary.work_id && e->boundary.thread_id==GetCurrentThreadId());running=false;}};
 auto token=api->v2.listen(&listener); assert(token);
 VirtualMachine vm; Stack s{&root}; CodeTasklet t{{},&s,&vm};
 code={OpCode::kCALLSTATIC,OpCode::kRETURN,OpCode::kRETURN};
 t.Process();assert(!running && (trace==vector<string>{"Root","Leaf","Root"}));
 trace.clear();vm.state=VirtualMachine::FunctionCallStatus::kStalled;t.Process();
 assert(!running && trace==vector<string>{"Root"});
 code.assign(100,OpCode::kNOP);
 thread other([&]{t.Process();});other.join();
 s.freezeState=Stack::FreezeState::kFreezing;t.Process();
 assert(!running && (trace==vector<string>{"Root","Root","requeue","Root","freeze"}));
 assert(api->v2.retire(token)==OP_DRAINED);
 puts("PASS actual Process/HandleCALL/HandleRETURN with stand-in VM: nested return, stall, migration, requeue, freeze");
}
