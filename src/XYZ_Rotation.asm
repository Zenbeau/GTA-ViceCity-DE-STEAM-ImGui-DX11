.data

.code
ALIGN 16

EXTERN moduleBase : QWORD
EXTERN rotation_Flag : BYTE
EXTERN JumpBack7 : QWORD
EXTERN conditionaljumpD : QWORD

FreezeRotation PROC
newmemG:
    cmp byte ptr [rotation_Flag], 0
	je codeG
	push rsi
	mov rsi, [moduleBase]
	cmp rcx, [rsi + 5247A80h]
	pop rsi
	jne codeG
	ret

codeG:
    sub rsp,28h
	test byte ptr [rcx+000001DBh],01
	je conditionD
	xor eax,eax
	jmp [JumpBack7]

conditionD:
    jmp [conditionaljumpD]

FreezeRotation ENDP
END