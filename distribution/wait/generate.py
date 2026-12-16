from pathlib import Path
import sys
root=Path(__file__).resolve().parent
src=root.parent
fork=Path(sys.argv[1]) if len(sys.argv)>1 else src/'fork'
s=(src/'OpenPapyrus/src/engine/BSScript/Internal/VirtualMachine.cpp').read_text()
# Reconstruct the unpatched control in memory. The actual tree stays intact.
orig=s
hunks=[]
for line in (root/'wait.patch').read_text().splitlines(keepends=True):
 if line.startswith('@@ '): hunks.append([])
 elif hunks: hunks[-1].append(line)
assert len(hunks)==8
for lines in reversed(hunks):
 old=''.join(x[1:] for x in lines if x.startswith(('-', ' ')))
 new=''.join(x[1:] for x in lines if x.startswith(('+', ' ')))
 assert orig.count(new)==1
 orig=orig.replace(new,old)
assert s.count('= ObserveCall(')==2 and 'entry.Start(OP_PROFILE_ENTRY' in s

import re
def part(st,a,b):
 i=st.index(a);return st[i:st.index(b,i)]
def clean(s):return re.sub('(?m)^#(?:include|pragma).*','',s)
base=src/'OpenPapyrus/src/engine/Stack/Suspension'
lock=(fork/'src/RE/O/Object.cpp').read_text()
for name,v in [('before',orig),('after',s)]:
 retry=part(v,'// A retry decodes','// Check 1:') if name=='after' else ''
 a=part(v,'// Check 3: Call on invalid object','// Gives back only the lock')
 a=a[a.index('//'+' Check 4:' if name=='before' else 'const auto topFrame ='):]
 ret=part(v,'bool VirtualMachine::AttemptFunctionReturn','void VirtualMachine::ProcessResetQueue')
 m=part(v,'case FunctionMessage::Type::kReturn:', 'default:')
 data=dict(drop=part(v,'auto topFrame = stack->top;\n\t\t\t\t\twhile (topFrame != nullptr)', '\n\t\t\t\t}'),lock=part(lock,'bool Object::TryLockToStack','void Object::ReleaseProperties'),header=clean((base/'SuspendedStackManager.h').read_text()),manager=clean((base/'SuspendedStackManager.cpp').read_text()),exchange=part(v,'bool ExchangeObjectLock','// Guarded like'),retry=retry,call=a,ret=ret,queued=part(m,'{','break;'))
 end=v.index('bool VirtualMachine::AttemptFunctionReturn')
 tail=v[:end].rstrip()[:-1]
 data['take']=part(v,'const auto releaseTakenLock =','const auto abortCall')
 data['closed']=tail[tail.rindex('\n\t\t'+('releaseTakenLock();' if name=='after' else 'if (controlled) {')):]
 data['hand']=part(v,'// The window closed','\n\t\t\t\t\t\t}')
 t=(root/'harness.in').read_text()
 for key,value in data.items():t=t.replace('@'+key+'@',value)
 (root/(name+'.cpp')).write_text('#define FIXED '+str(int(name=='after'))+'\n'+t)
