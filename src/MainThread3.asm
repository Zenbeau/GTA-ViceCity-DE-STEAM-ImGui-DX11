.data

.code
ALIGN 16

EXTERN JumpBack9 : QWORD
EXTERN OrderStuff : PROC

MainThread3 PROC
newmemJ:
    sub rsp,160h
    movups [rsp],xmm0
    movups [rsp+010h],xmm1
    movups [rsp+020h],xmm2
    movups [rsp+030h],xmm3
    movups [rsp+040h],xmm4
    movups [rsp+050h],xmm5
    movups [rsp+060h],xmm6
    movups [rsp+070h],xmm7
    movups [rsp+080h],xmm8
    movups [rsp+090h],xmm9
    movups [rsp+100h],xmm10
    movups [rsp+110h],xmm11
    movups [rsp+120h],xmm12
    movups [rsp+130h],xmm13
    movups [rsp+140h],xmm14
    movups [rsp+150h],xmm15

	push rax
    push rbx
    push rcx
    push rdx
    push rdi
    push rsi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15
    sub rsp,20h
    call OrderStuff
    add rsp,20h
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rsi
    pop rdi
    pop rdx
    pop rcx
    pop rbx
    pop rax

    movups xmm0,[rsp]
    movups xmm1,[rsp+010h]
    movups xmm2,[rsp+020h]
    movups xmm3,[rsp+030h]
    movups xmm4,[rsp+040h]
    movups xmm5,[rsp+050h]
    movups xmm6,[rsp+060h]
    movups xmm7,[rsp+070h]
    movups xmm8,[rsp+080h]
    movups xmm9,[rsp+090h]
    movups xmm10,[rsp+100h]
    movups xmm11,[rsp+110h]
    movups xmm12,[rsp+120h]
    movups xmm13,[rsp+130h]
    movups xmm14,[rsp+140h]
    movups xmm15,[rsp+150h]
    add rsp,160h
    
codeJ:
	mov rax,rsp
    mov [rax+08h],rbx
    mov [rax+010h],rdx
    push rbp
    push rsi
    push rdi
    jmp [JumpBack9]

MainThread3 ENDP
END