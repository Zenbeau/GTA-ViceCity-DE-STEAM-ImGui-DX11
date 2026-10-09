.data

.code
ALIGN 16

EXTERN moduleBase : QWORD
EXTERN ohk_flag : BYTE
EXTERN JumpBack1 : QWORD
EXTERN dmgVal : DWORD

OneHitKill PROC
newmemF:
	cmp [ohk_flag],0
	je codeF
	push rbx
	mov rbx,[moduleBase]
	cmp rcx,[rbx + 4E2A628h]  ; check victim for player
	je point_A				  ; if victim = player, jump to original code
	cmp rdx,[rbx + 4E2A628h]  ; check damager for player
	pop rbx
	jne codeF				  ; if damager != player, jump to original code
	
	movss xmm3,[dmgVal]       ; apply Super Damage

	push rbx
	mov rbx,[moduleBase]
	movzx eax,byte ptr [rbx + 508749Bh]
	pop rbx
	xor r15b,r15b
	movaps [rsp+00000080h],xmm8
	jmp [JumpBack1]

point_A:
	pop rbx

codeF:
    push rbx
	mov rbx,[moduleBase]
	movzx eax,byte ptr [rbx + 508749Bh]
	pop rbx
	xor r15b,r15b
	movaps [rsp+00000080h],xmm8
	jmp [JumpBack1]

OneHitKill ENDP
END