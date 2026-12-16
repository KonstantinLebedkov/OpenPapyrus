from pathlib import Path
import re
a=Path(__file__).resolve().parent
s=(a.parents[1]/'src/engine/BSScript/Internal/CodeTasklet.cpp').read_text()
core=s[s.index('struct CpuInterval {'):s.index('void CodeTasklet::CompleteFunctionCall(')]+s[s.index('bool CodeTasklet::HandleCALL('):s.index('void CodeTasklet::HandleSTRCAT(')]
stub='enum class OpCode {'+','.join(sorted(set(re.findall(r'case OpCode::(\w+)',core))))+'};\n'
stub+='\n'.join('void '+n+'(BSBitReader&,bool=false){}' for n in sorted(set(re.findall(r'(Handle\w+)\(instructionReader',core))-{'HandleCALL','HandleRETURN'}))
(Path.cwd()/'ByteAdapter.inc').write_text(core)
(Path.cwd()/'Opcodes.inc').write_text(stub)
