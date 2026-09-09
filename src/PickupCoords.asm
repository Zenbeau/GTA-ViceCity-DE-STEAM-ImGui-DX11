.data

.code
ALIGN 16

EXTERN moduleBase : QWORD
EXTERN JumpBack6 : QWORD
EXTERN HiddenPackage_Coords : QWORD
EXTERN Rampage_Coords : QWORD
EXTERN PSafehouse_Coords : QWORD
EXTERN PAsset_Coords : QWORD

PickupCoords PROC
newmemH:
	cmp dword ptr [rcx+028h],019A0000h
	je HiddenPackage
	cmp dword ptr [rcx+028h],017F0000h
	je Rampage
	cmp dword ptr [rcx+028h],01970000h
	je PSafehouse
	cmp dword ptr [rcx+028h],01960000h
	je PAsset
	jmp codeH
	
HiddenPackage:
	push rbx
	lea rbx,[rcx+04]
	mov [HiddenPackage_Coords],rbx
	pop rbx
	jmp codeH

Rampage:
	push rbx
	lea rbx,[rcx+04]
	mov [Rampage_Coords],rbx
	pop rbx
	jmp codeH

PSafehouse:
	push rbx
	lea rbx,[rcx+04]
	mov [PSafehouse_Coords],rbx
	pop rbx
	jmp codeH

PAsset:
	push rbx
	lea rbx,[rcx+04]
	mov [PAsset_Coords],rbx
	pop rbx
	jmp codeH

codeH:
	movss xmm1,dword ptr [rcx+04]
    movss xmm0,dword ptr [rcx]
    movss dword ptr [rax+38h],xmm0
    jmp [JumpBack6]

PickupCoords ENDP
END