.data

.code
ALIGN 16

EXTERN moduleBase : QWORD
EXTERN vFly_Flag : BYTE
EXTERN controllerVehicleFlyActive : BYTE
EXTERN JumpBack7 : QWORD
EXTERN conditionaljumpD : QWORD

VehicleFlyRotation PROC
newmemG:
	cmp byte ptr [vFly_Flag], 0
	je codeG
	cmp byte ptr [controllerVehicleFlyActive], 0
	je codeG
	push rsi
	mov rsi, [moduleBase]
	mov rsi, [rsi + 4E2A628h]
	test rsi, rsi
	je notOccupied
	cmp byte ptr [rsi+558h], 0
	je notOccupied
	cmp rcx, [rsi+550h]
	pop rsi
	jne codeG
	mov dword ptr [rcx+108h], 0
	mov dword ptr [rcx+10Ch], 0
	mov dword ptr [rcx+110h], 0
	ret
notOccupied:
	pop rsi

codeG:
    sub rsp,28h
	test byte ptr [rcx+000001DBh],01
	je conditionD
	xor eax,eax
	jmp [JumpBack7]

conditionD:
    jmp [conditionaljumpD]

VehicleFlyRotation ENDP
END