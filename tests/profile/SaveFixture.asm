; Standalone x64 fixture. The first instruction is the one displaced on 1.7.104.
EXTERN OriginalBody:PROC
PUBLIC ManagerEntry
PUBLIC FixtureSpace
.code
ALIGN 16
ManagerEntry PROC
    mov dword ptr [rsp+18h], r8d
    push rbp
    push rsi
    push rdi
    push r12
    pop r12
    pop rdi
    pop rsi
    pop rbp
    mov r8d, dword ptr [rsp+18h]
    jmp OriginalBody
ManagerEntry ENDP
ALIGN 16
FixtureSpace BYTE 24 DUP (0CCh)
END
