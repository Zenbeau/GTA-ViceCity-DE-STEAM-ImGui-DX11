.data

.code
ALIGN 16

EXTERN moduleBase : QWORD
EXTERN ammo_flag : BYTE
EXTERN JumpBack4 : QWORD
EXTERN conditionaljumpA : QWORD
EXTERN conditionaljumpB : QWORD

InfiniteAmmo PROC
newmemD:
	cmp byte ptr [ammo_flag], 0
	je codeD
	push rsi
    mov rsi,[moduleBase]
    cmp rdi,[rsi + 4E2A628h]
    pop rsi
    jne codeD
    mov dword ptr [rbx+0Ch],9931
    mov dword ptr [rbx+08],31
    
codeD:
	cmp dword ptr [rbx+08],00
    jg conditionA
    mov ecx,[rbx+0Ch]
    test ecx,ecx
    jng conditionB
    jmp [JumpBack4]
    
conditionA:
    jmp [conditionaljumpA]

conditionB:
    jmp [conditionaljumpB]

InfiniteAmmo ENDP
END