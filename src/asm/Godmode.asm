.data

.code
ALIGN 16

EXTERN moduleBase : QWORD
EXTERN Godmode_flag : BYTE
EXTERN JumpBack0 : QWORD

Godmode PROC
newmemA:
	cmp byte ptr [Godmode_flag], 0
	je codeA
	push rsi
	mov rsi, [moduleBase]
	cmp rcx, [rsi + 4E2A628h]
	pop rsi
	jne codeA
	ret

codeA:
	push rbx
	push rbp
	push rdi
	push r13
	push r15
	sub rsp,000000B0h
    jmp [JumpBack0]

Godmode ENDP
END