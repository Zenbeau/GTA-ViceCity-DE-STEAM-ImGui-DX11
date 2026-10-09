#define WIN32_LEAN_AND_MEAN
#include "TrainerLog.h"
#include "TrainerNavigation.h"
#include "../ext/MinHook/MinHook.h"
#if _WIN64 
#pragma comment(lib, "../ext/MinHook/libMinHook.x64.lib")
#else
#pragma comment(lib, "../ext/MinHook/libMinHook.x86.lib")
#endif

#include "../ext/ImGui/imgui.h"
#include "../ext/ImGui/imgui_internal.h"
#include "../ext/ImGui/imgui_impl_win32.h"
#include "../ext/ImGui/imgui_impl_dx11.h"
#include <d3d11.h>
#pragma comment(lib, "d3d11.lib")

#include <iostream>
#include <vector>
#include <cstdint>
#include <cmath>
#include <atomic>
#include "TrainerInputCapture.h"
#include <Windows.h>
#include "globals.h"
#include <mmsystem.h>  // for playing sounds
#include "../ext/assets/Font.h"
#include "appearance.h"
#pragma comment(lib, "Winmm.lib")  // for playing sounds


// Globals
HINSTANCE dll_handle;

bool show = false; // used to toggle menu
std::atomic<bool> Detach_ImGui{ false };

// boolean checks to avoid 0x8000 hotkeys from spamming
bool insertLast = false;
bool num0Last = false, num1Last = false, num2Last = false, num3Last = false, num4Last = false;
bool num5Last = false, num6Last = false, num7Last = false, num8Last = false, num9Last = false;
bool f6Last = false, f7Last = false;

// Gets "ViceCity.exe" base module address
HMODULE hModule = GetModuleHandle(NULL);
uintptr_t moduleBase = reinterpret_cast<uintptr_t>(hModule);

// Godmode
bool Godmode_flag = false;
uintptr_t JumpBack0{};

// One Hit Kill
bool ohk_flag{};
uintptr_t JumpBack1{};
float dmgVal{ 2000 };

// Infinite Stamina
bool stamina_flag{ false };
static float staminaValue{};

// Wanted Level
bool wanted_flag{};
uintptr_t JumpBack2{};
static DWORD wantedLevel{};
static DWORD chaosLevel{};

// Free Mouse Cursor
uintptr_t JumpBack3{};

// Infinite Ammo
bool ammo_flag{};
uintptr_t JumpBack4{};
uintptr_t conditionaljumpA{ moduleBase + 0x11F8926 };
uintptr_t conditionaljumpB{ moduleBase + 0x11F8E63 };

// for calling functions from the Main Thread
uintptr_t JumpBack9{};

// Infinite Vehicle Health
bool vehicleHP_flag{};
static float vehicleHP{ 1000 };
// Repair Vehicle
bool vehicle_flag{};

// Independent horizontal movement and vertical flight; each pair shares one modifier.
bool pSpeed_Flag = false;
bool pFly_Flag = false;
float playerSpeed{ 0.55f };
bool vSpeed_Flag = false;
bool vFly_Flag = false;
bool controllerVehicleFlyActive = false;
float vehicleSpeed{ 0.60f };

// Automatic Vehicle Fly rotation hook
uintptr_t JumpBack7{};
uintptr_t conditionaljumpD{ moduleBase + 0x10B8CD1 };

// Teleport to Waypoint
//bool waypoints_flag{};
uintptr_t waypointBase{};
uintptr_t JumpBack8{};

// Freeze Mission Timer
bool timer1_flag{};
uintptr_t JumpBack5{};
uintptr_t conditionaljumpC{ moduleBase + 0x10A43FF };

// Pickup Coords (Hidden packages, rampage, bribes etc.)
//bool Pickup_Flag{};
uintptr_t JumpBack6{};
uintptr_t HiddenPackage_Coords{};
uintptr_t Rampage_Coords{};
uintptr_t PSafehouse_Coords{};
uintptr_t PAsset_Coords{};


// Change Time of Day
bool time_Flag{};

// Can't Fall Off Bike
bool toggle10{ false };
uintptr_t JumpBack10{};
uintptr_t conditionaljumpF{ moduleBase + 0x11BDC63 };

// Function for access rights to a specific memory with specific length ... setting bytes / hook/inject
bool Far_Hook(void* hookAddress, void* functionA, size_t len)
{
	if (len < 14)
	{
		return false;
	}

	DWORD protection;
	TRAINER_LOG_WIN32("VirtualProtect", VirtualProtect(hookAddress, len, PAGE_EXECUTE_READWRITE, &protection));

	memset(hookAddress, 0x00, len);

	*(WORD*)hookAddress = 0x25FF; //Far jump
	*(uintptr_t*)((uintptr_t)hookAddress + 6) = (uintptr_t)(functionA);

	if (len > 14)
	{
		uintptr_t nop_offset = (uintptr_t)hookAddress + 14;

		memset((void*)nop_offset, 0x90, len - 14);
	}

	DWORD temp;
	TRAINER_LOG_WIN32("VirtualProtect", VirtualProtect(hookAddress, len, protection, &temp));

	return true;
}

// Function for restoring bytes back 
void setmemory_back(void* AddressHere, BYTE* value, unsigned int Length)
{
	DWORD Protector;
	TRAINER_LOG_WIN32("VirtualProtect", VirtualProtect(AddressHere, Length, PAGE_EXECUTE_READWRITE, &Protector));

	memcpy(AddressHere, value, Length); // No need to cast value to BYTE*

	DWORD Temporary;
	TRAINER_LOG_WIN32("VirtualProtect", VirtualProtect(AddressHere, Length, Protector, &Temporary));
}

namespace mem
{
	uintptr_t FindAddress(uintptr_t ptr, std::vector<unsigned int> offsets)
	{
		uintptr_t address = ptr;
		for (unsigned int i = 0; i < offsets.size(); ++i)
		{
			address = *(uintptr_t*)address;

			if (address == NULL)
			{
				break;
			}

			address += offsets[i];
		}
		return address;
	}
}

uintptr_t Get_Player_Object2();

extern HWND window;

struct FlyControllerInput
{
	float stickX = 0.0f;
	float stickY = 0.0f;
	bool move = false;
	bool connected = false;
	bool ascend = false;
	bool descend = false;
};

static FlyControllerInput GetFlyControllerInput()
{
	FlyControllerInput input;
	if (show || GetForegroundWindow() != window)
		return input;

	XINPUT_STATE state{};
	if (!TrainerInputCapture::ReadControllerState(state))
		return input;

	const XINPUT_GAMEPAD& pad = state.Gamepad;
	input.connected = true;
	input.move = (pad.wButtons & XINPUT_GAMEPAD_A) != 0;
	input.ascend = (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
	input.descend = (pad.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) != 0;

	const float x = static_cast<float>(pad.sThumbLX);
	const float y = static_cast<float>(pad.sThumbLY);
	const float magnitude = std::sqrt(x * x + y * y);
	if (magnitude > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE)
	{
		const float amount = (magnitude - XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE) /
			(32767.0f - XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
		const float scale = (amount < 1.0f ? amount : 1.0f) / magnitude;
		input.stickX = x * scale;
		input.stickY = y * scale;
	}
	return input;
}

// Flight commands are applied on the game thread. Positions are moved only by
// the native physics/collision solver, never by Fly writing matrix coordinates.
struct FlightGravityState
{
	uintptr_t entity = 0; // Registered engine reference: cleared on destruction.
	bool originallyEnabled = false;
};

static FlightGravityState playerFlightGravity, vehicleFlightGravity;
static std::atomic<bool> flightCleanupComplete{ false };

static uintptr_t GetOccupiedPlayerVehicle()
{
	const uintptr_t player = Get_Player_Object2();
	// Verified in CPlayerPed_ProcessControl (+1150FF0). The vehicle pointer
	// alone remains populated after exiting; bInVehicle must also be checked.
	return player && *(BYTE*)(player + 0x558) ?
		*(uintptr_t*)(player + 0x550) : 0;
}

static void ReleaseFlightGravity(FlightGravityState& state)
{
	if (state.entity)
	{
		BYTE& flags = *(BYTE*)(state.entity + 0x1DA);
		flags = (flags & ~2u) | (state.originallyEnabled ? 2u : 0u);
		*(float*)(state.entity + 0x104) = 0.0f;
		if (state.originallyEnabled && (*(DWORD*)(state.entity + 0x6C) & 7) == 2)
		{
			// Vice City can put a motionless hovering automobile to sleep.
			// CAutomobile_ProcessControl (+11AD080) then skips gravity until
			// its sleep counter is reset; restoring bApplyGravity alone is insufficient.
			*(BYTE*)(state.entity + 0x179) = 0;
			*(DWORD*)(state.entity + 0x6C) &= ~0x400u; // bIsStatic; keep collision enabled.
			if (!*(uintptr_t*)(state.entity + 0x170))
			{
				using AddToMovingList = void(__fastcall*)(uintptr_t);
				reinterpret_cast<AddToMovingList>(moduleBase + 0x10B7060)(state.entity);
			}
		}
		using CleanReference = void(__fastcall*)(uintptr_t, uintptr_t*);
		reinterpret_cast<CleanReference>(moduleBase + 0x10CC040)(state.entity, &state.entity);
	}
	state = {};
}

static bool HoldFlightGravity(FlightGravityState& state, uintptr_t entity)
{
	if (state.entity != entity)
	{
		ReleaseFlightGravity(state);
		state.entity = entity;
		state.originallyEnabled = (*(BYTE*)(entity + 0x1DA) & 2) != 0;
		using RegisterReference = void(__fastcall*)(uintptr_t, uintptr_t*, bool);
		reinterpret_cast<RegisterReference>(moduleBase + 0x10CBFE0)(entity, &state.entity, false);
		// RegisterReference can fail if the game's reference pool is full.
		// In that case leave gravity intact and retain no unregistered pointer.
		bool registered = false;
		uintptr_t node = *(uintptr_t*)(entity + 0x80);
		for (int count = 0; node && count < 1024; ++count)
		{
			if (*(uintptr_t*)(node + 8) == reinterpret_cast<uintptr_t>(&state.entity))
			{
				registered = true;
				break;
			}
			node = *(uintptr_t*)node;
		}
		if (!registered)
		{
			state = {};
			return false;
		}
	}
	// Only bApplyGravity changes. Collision, collision forces and world
	// registration remain enabled. Verified in CPhysical_ProcessControl.
	*(BYTE*)(entity + 0x1DA) &= ~2u;
	return true;
}

static float GetFlightSpeed(float speed)
{
	if (GetAsyncKeyState('T') & 0x8000) speed *= 2.0f;
	else if (GetAsyncKeyState('G') & 0x8000) speed *= 0.5f;
	return speed;
}

static void GetFlightCameraHeading(float& x, float& y)
{
	x = *(float*)(moduleBase + 0x4E2A204);
	y = -*(float*)(moduleBase + 0x4E2A200);
	const float length = std::sqrt(x * x + y * y);
	if (std::isfinite(length) && length > 0.0001f)
	{
		x /= length;
		y /= length;
	}
	else
	{
		x = 0.0f;
		y = 1.0f;
	}
}

static void SetFlightHorizontalVelocity(uintptr_t entity, float speed, float x, float y)
{
	const float length = std::sqrt(x * x + y * y);
	if (!std::isfinite(length)) return;
	// Combining keyboard and controller must not bypass the velocity bound.
	const float scale = length > 1.0f ? speed / length : speed;
	*(float*)(entity + 0xFC) = x * scale;
	*(float*)(entity + 0x100) = y * scale;
}

static void SetLevelVehicleHeading(uintptr_t matrix, float forwardX, float forwardY);
static uintptr_t playerFlightMovementEntity = 0;
static bool playerFlightMovementApplied = false;

static bool TraceFlightGround(uintptr_t entity, const float* origin, float endZ, void* contact)
{
	float end[3] = { origin[0], origin[1], endZ };
	uintptr_t hitEntity = 0;
	using LineOfSight = bool(__fastcall*)(const float*, const float*, void*, uintptr_t*,
		bool, bool, bool, bool, bool, bool, bool, bool, uintptr_t, void*, float);
	return reinterpret_cast<LineOfSight>(moduleBase + 0x10DCC90)(origin, end, contact,
		&hitEntity, true, true, false, true, true, false, false, false, entity, nullptr, 0.0f);
}

static bool PlayerHasGroundContact(uintptr_t player, uintptr_t matrix)
{
	if ((*(DWORD*)(player + 0x20C) & 1) != 0) return true;
	// Use the same foot height as CPed_ProcessEntityCollision (+1101260).
	using FootHeight = float(__fastcall*)(uintptr_t);
	const float height = reinterpret_cast<FootHeight>(moduleBase + 0x111AA70)(player);
	if (!std::isfinite(height) || height <= 0.0f || height > 10.0f) return false;
	float origin[3] = { *(float*)(matrix + 0x30), *(float*)(matrix + 0x34),
		*(float*)(matrix + 0x38) };
	alignas(16) float contact[20] = {};
	const bool hit = TraceFlightGround(player, origin, origin[2] - height - 0.10f, contact);
	return hit && std::isfinite(contact[2]) && std::isfinite(contact[6]) &&
		contact[6] >= 0.5f && origin[2] - height - contact[2] <= 0.10f &&
		*(float*)(player + 0x104) <= 0.0f;
}

void PlayerFly_Function()
{
	const uintptr_t player = Get_Player_Object2();
	const uintptr_t matrix = player ? (player + 8) : 0;
	if (!matrix || GetOccupiedPlayerVehicle())
	{
		ReleaseFlightGravity(playerFlightGravity);
		playerFlightMovementEntity = 0;
		playerFlightMovementApplied = false;
		return;
	}
	if (playerFlightMovementEntity != player)
	{
		playerFlightMovementEntity = player;
		playerFlightMovementApplied = false;
	}
	const FlyControllerInput controller = GetFlyControllerInput();
	const float speed = GetFlightSpeed(playerSpeed);
	float forwardX, forwardY;
	GetFlightCameraHeading(forwardX, forwardY);
	const bool keyboardForward = (GetAsyncKeyState(VK_LSHIFT) & 0x8000) != 0;
	const float x = controller.move ? controller.stickX : 0.0f;
	const float y = (keyboardForward ? 1.0f : 0.0f) + (controller.move ? controller.stickY : 0.0f);
	const float directionX = forwardX * y + forwardY * x;
	const float directionY = forwardY * y - forwardX * x;
	const bool moving = pSpeed_Flag && (directionX != 0.0f || directionY != 0.0f);
	const bool up = pFly_Flag && ((GetAsyncKeyState(VK_SPACE) & 0x8000) || controller.ascend);
	const bool down = pFly_Flag && ((GetAsyncKeyState(VK_CAPITAL) & 0x8000) || controller.descend);
	const bool grounded = PlayerHasGroundContact(player, matrix);
	if (!pFly_Flag)
		ReleaseFlightGravity(playerFlightGravity);
	else if (grounded && !up)
	{
		// Retain native standing and gravity for horizontal movement on the floor.
		// Only ascent leaves standing; releasing movement on ground stops sliding.
		ReleaseFlightGravity(playerFlightGravity);
		*(float*)(player + 0x104) = (*(DWORD*)(player + 0x20C) & 1) ? 0.0f : -0.02f;
	}
	else
	{
		if (!HoldFlightGravity(playerFlightGravity, player)) return;
		if (up) *(DWORD*)(player + 0x20C) &= ~1u;
		const float flySpeed = GetFlightSpeed(playerSpeed);
		*(float*)(player + 0x104) = up ? flySpeed : (down ? -flySpeed : 0.0f);
	}
	if (moving)
	{
		SetFlightHorizontalVelocity(player, speed, directionX, directionY);
		// CPed_UpdatePosition (+121CEB0) constructs forward=(-sin(h),cos(h)).
		// Keep current/target headings and the collision/render matrix in agreement.
		const float heading = std::atan2(-directionX, directionY);
		*(float*)(player + 0x504) = heading;
		*(float*)(player + 0x508) = heading;
		SetLevelVehicleHeading(matrix, directionX, directionY);
	}
	else if ((!grounded && pSpeed_Flag) || playerFlightMovementApplied)
	{
		// Releasing Speed movement stops momentum without another A press.
		SetFlightHorizontalVelocity(player, 0.0f, 0.0f, 0.0f);
	}
	playerFlightMovementApplied = moving;
}

using PlayerProcessControl = void(__fastcall*)(uintptr_t);
static PlayerProcessControl originalPlayerProcessControl = nullptr;

static void __fastcall FlightPlayerProcessControl(uintptr_t entity)
{
	originalPlayerProcessControl(entity);
	// Native control updates standing/tasks first. Set flight velocity afterwards,
	// before world collision, including when a stationary ped skips collision.
	if (!Detach_ImGui.load() && (pFly_Flag || pSpeed_Flag || playerFlightMovementApplied) &&
		entity == Get_Player_Object2())
		PlayerFly_Function();
}

struct ControllerVehicleFlightState
{
	uintptr_t vehicle = 0;
	bool hovering = false;
	bool landed = false;
	bool descending = false;
	float lastZ = 0.0f;
	ULONGLONG descentBlockedSince = 0;
};

static ControllerVehicleFlightState controllerVehicleFlight;

static void ResetControllerVehicleFlight()
{
	controllerVehicleFlyActive = false;
	ReleaseFlightGravity(vehicleFlightGravity);
	controllerVehicleFlight = {};
}

static void SetLevelVehicleHeading(uintptr_t matrix, float forwardX, float forwardY)
{
	const float length = std::sqrt(forwardX * forwardX + forwardY * forwardY);
	if (!std::isfinite(length))
		return;
	if (length < 0.0001f)
	{
		// A car pointing vertically has no usable horizontal forward vector.
		forwardX = 0.0f;
		forwardY = 1.0f;
	}
	else
	{
		forwardX /= length;
		forwardY /= length;
	}
	// Verified in CPhysical_ApplyTurnSpeed (ViceCity.exe+10B8CB0):
	// matrix +0 = right, +10 = forward, +20 = up; preserve row padding/flags.
	*(float*)(matrix + 0x00) = forwardY;
	*(float*)(matrix + 0x04) = -forwardX;
	*(float*)(matrix + 0x08) = 0.0f;
	*(float*)(matrix + 0x10) = forwardX;
	*(float*)(matrix + 0x14) = forwardY;
	*(float*)(matrix + 0x18) = 0.0f;
	*(float*)(matrix + 0x20) = 0.0f;
	*(float*)(matrix + 0x24) = 0.0f;
	*(float*)(matrix + 0x28) = 1.0f;
}

static bool VehicleHasWheelContact(uintptr_t vehicle)
{
	// CAutomobile vtable and previous suspension compression verified in
	// CAutomobile constructor / ProcessControl, then sampled through CE.
	// Restrict these subclass fields to the verified automobile layout.
	if (*(uintptr_t*)vehicle != moduleBase + 0x40F74C0) return false;
	int supportedWheels = 0;
	for (int i = 0; i < 4; ++i)
	{
		const float compression = *(float*)(vehicle + 0x644 + i * sizeof(float));
		if (std::isfinite(compression) && compression >= -0.25f && compression < 0.999f)
			++supportedWheels;
	}
	return supportedWheels >= 2;
}

static float GetVehicleDescentSpeed(uintptr_t vehicle, uintptr_t matrix, float speed)
{
	// Native CEntity_GetColModel; bounding-box min Z verified against collision code.
	using GetColModel = uintptr_t(__fastcall*)(uintptr_t);
	const uintptr_t colModel = ((GetColModel)(moduleBase + 0x1097B60))(vehicle);
	if (!colModel) return speed;
	const float minZ = *(float*)(colModel + 0x18);
	if (!std::isfinite(minZ) || minZ > 0.0f || minZ < -10.0f) return speed;
	const float timeStep = *(float*)(moduleBase + 0x4DEF5B0);
	if (!std::isfinite(timeStep) || timeStep <= 0.0f) return speed;
	// Brake only within the final few units; allow for wheels below the body.
	const float approach = 1.0f + speed * timeStep * 2.0f;
	float origin[3] = { *(float*)(matrix + 0x30), *(float*)(matrix + 0x34),
		*(float*)(matrix + 0x38) };
	alignas(16) float contact[20] = {};
	const bool hit = TraceFlightGround(vehicle, origin,
		origin[2] + minZ - 0.35f - approach, contact);
	// Upward-facing surfaces only: a wall must not trigger landing braking.
	if (!hit || !std::isfinite(contact[2]) || contact[6] < 0.5f) return speed;
	const float clearance = origin[2] + minZ - 0.35f - contact[2];
	if (clearance >= approach) return speed;
	const float touchdownSpeed = speed < 0.06f ? speed : 0.06f;
	const float ratio = clearance > 0.0f ? clearance / approach : 0.0f;
	return touchdownSpeed + (speed - touchdownSpeed) * ratio;
}

static uintptr_t vehicleSpeedMovementEntity = 0;
static bool vehicleSpeedMovementApplied = false;

static void VehicleSpeed_Function()
{
	const uintptr_t vehicle = GetOccupiedPlayerVehicle();
	const uintptr_t matrix = vehicle ? (vehicle + 8) : 0;
	if (!matrix)
	{
		vehicleSpeedMovementEntity = 0;
		vehicleSpeedMovementApplied = false;
		return;
	}
	if (vehicleSpeedMovementEntity != vehicle)
	{
		vehicleSpeedMovementEntity = vehicle;
		vehicleSpeedMovementApplied = false;
	}
	const FlyControllerInput controller = GetFlyControllerInput();
	const bool keyboardForward = (GetAsyncKeyState(VK_LSHIFT) & 0x8000) != 0;
	const float x = controller.move ? controller.stickX : 0.0f;
	const float y = (keyboardForward ? 1.0f : 0.0f) + (controller.move ? controller.stickY : 0.0f);
	const bool moving = vSpeed_Flag && (x != 0.0f || y != 0.0f);
	if (moving)
	{
		float forwardX, forwardY;
		GetFlightCameraHeading(forwardX, forwardY);
		const float directionX = forwardX * y + forwardY * x;
		const float directionY = forwardY * y - forwardX * x;
		SetFlightHorizontalVelocity(vehicle, GetFlightSpeed(vehicleSpeed), directionX, directionY);
		// Horizontal steering belongs to Speed, independently of hover/Fly.
		SetLevelVehicleHeading(matrix, directionX, directionY);
		*(float*)(vehicle + 0x108) = 0.0f;
		*(float*)(vehicle + 0x10C) = 0.0f;
		*(float*)(vehicle + 0x110) = 0.0f;
	}
	else if (vehicleSpeedMovementApplied || (vSpeed_Flag && controllerVehicleFlyActive))
		SetFlightHorizontalVelocity(vehicle, 0.0f, 0.0f, 0.0f);
	vehicleSpeedMovementApplied = moving;
}

void VehicleFly_Function()
{
	const uintptr_t vehicle = GetOccupiedPlayerVehicle();
	const uintptr_t matrix = vehicle ? (vehicle + 8) : 0;
	if (!matrix)
	{
		ResetControllerVehicleFlight(); // Exited: restore gravity on the old car.
		return;
	}
	const float z = *(float*)(matrix + 0x38);
	if (controllerVehicleFlight.vehicle != vehicle ||
		(controllerVehicleFlight.hovering && vehicleFlightGravity.entity != vehicle))
	{
		ResetControllerVehicleFlight();
		controllerVehicleFlight.vehicle = vehicle;
		controllerVehicleFlight.lastZ = z;
	}
	const FlyControllerInput controller = GetFlyControllerInput();
	const bool up = (GetAsyncKeyState(VK_SPACE) & 0x8000) || (controller.move && controller.ascend);
	const bool down = (GetAsyncKeyState(VK_CAPITAL) & 0x8000) || (controller.move && controller.descend);
	bool groundContact = VehicleHasWheelContact(vehicle);
	// Other vehicle types: confirm that native collision stopped descent,
	// rather than treating every wall contact as a landing.
	const bool blockedDown = controllerVehicleFlight.descending &&
		(*(DWORD*)(vehicle + 0x6C) & 0x200) &&
		std::fabs(z - controllerVehicleFlight.lastZ) < 0.01f &&
		std::fabs(*(float*)(vehicle + 0x104)) < 0.02f;
	const ULONGLONG now = GetTickCount64();
	if (blockedDown)
	{
		if (!controllerVehicleFlight.descentBlockedSince)
			controllerVehicleFlight.descentBlockedSince = now;
		groundContact |= now - controllerVehicleFlight.descentBlockedSince >= 120;
	}
	else controllerVehicleFlight.descentBlockedSince = 0;
	controllerVehicleFlight.lastZ = z;
	if (down && !up && groundContact)
	{
		controllerVehicleFlight.hovering = false;
		controllerVehicleFlight.landed = true;
		controllerVehicleFlight.descending = false;
		controllerVehicleFlyActive = false;
		ReleaseFlightGravity(vehicleFlightGravity);
		return; // Held D-pad Down cannot repeatedly force a grounded car down.
	}
	if (up)
	{
		controllerVehicleFlight.landed = false;
		controllerVehicleFlight.hovering = true;
	}
	if (controllerVehicleFlight.landed && down && !up)
	{
		controllerVehicleFlyActive = false;
		ReleaseFlightGravity(vehicleFlightGravity);
		return;
	}
	controllerVehicleFlyActive = up || controllerVehicleFlight.hovering ||
		(down && !controllerVehicleFlight.landed);
	if (!controllerVehicleFlyActive)
	{
		ReleaseFlightGravity(vehicleFlightGravity);
		controllerVehicleFlight.descending = false;
		return; // Normal grounded driving when no flight input is held.
	}
	if (!HoldFlightGravity(vehicleFlightGravity, vehicle))
	{
		controllerVehicleFlyActive = false;
		return;
	}
	const float speed = GetFlightSpeed(vehicleSpeed);
	const float directionX = *(float*)(vehicle + 0xFC);
	const float directionY = *(float*)(vehicle + 0x100);
	if (vSpeed_Flag && directionX * directionX + directionY * directionY > 0.0001f)
		SetLevelVehicleHeading(matrix, directionX, directionY);
	else SetLevelVehicleHeading(matrix, *(float*)(matrix + 0x10), *(float*)(matrix + 0x14));
	// Use the selected vertical speed until the ground is close.
	const float downSpeed = down && !up ? GetVehicleDescentSpeed(vehicle, matrix, speed) : speed;
	*(float*)(vehicle + 0x104) = up ? speed : (down ? -downSpeed : 0.0f);
	controllerVehicleFlight.descending = down && !up;
}

uintptr_t Get_Player_Object()  // player+vehicle (shared)
{
	return *(uintptr_t*)(moduleBase + 0x4E2A4D0);
}

float XPos = 0.0f;
float YPos = 0.0f;
float ZPos = 0.0f;
float XPos2 = 0.0f;
float YPos2 = 0.0f;
float ZPos2 = 0.0f;

void SaveLocation()  // Save Location for Teleport
{
	uintptr_t playerObj = Get_Player_Object();
	if (playerObj)
	{
		// Save Current Location Coordinates
		XPos = *(float*)((uintptr_t)playerObj + 0x38);
		YPos = *(float*)((uintptr_t)playerObj + 0x3C);
		ZPos = *(float*)((uintptr_t)playerObj + 0x40);
	}
}

void LoadLocation()  // Teleport to Saved Location
{
	uintptr_t playerObj = Get_Player_Object();
	if (playerObj)
	{
		// Save Coordinates for Undo Teleport
		XPos2 = *(float*)((uintptr_t)playerObj + 0x38);
		YPos2 = *(float*)((uintptr_t)playerObj + 0x3C);
		ZPos2 = *(float*)((uintptr_t)playerObj + 0x40);

		if (XPos != 0 && YPos != 0 && ZPos != 0)
		{
			// Load Coordinates to Teleport to Saved Location
			*(float*)((uintptr_t)playerObj + 0x38) = XPos;
			*(float*)((uintptr_t)playerObj + 0x3C) = YPos;
			*(float*)((uintptr_t)playerObj + 0x40) = ZPos;
		}
	}
}

void UndoLocation()
{
	uintptr_t playerObj = Get_Player_Object();
	if (playerObj && XPos2 != 0 && YPos2 != 0 && ZPos2 != 0)
	{
		*(float*)((uintptr_t)playerObj + 0x38) = XPos2;
		*(float*)((uintptr_t)playerObj + 0x3C) = YPos2;
		*(float*)((uintptr_t)playerObj + 0x40) = ZPos2;
	}
}

void WaypointTeleport()
{
	uintptr_t playerObj = Get_Player_Object();
	float waypointX = 0.0f;
	float waypointY = 0.0f;
	float waypointZ = 0.0f;
	
	if (waypointBase && playerObj)
	{
		// store waypoint coordinates in variables
		waypointX = *(float*)((uintptr_t)waypointBase + 0x05244C8C);
		waypointY = *(float*)((uintptr_t)waypointBase + 0x05244C90);
		waypointZ = *(float*)((uintptr_t)waypointBase + 0x05244C94);

		// teleport to those waypoint coordinates if waypoints aren't pointing to default centre of map (coordinate 0)
		if (waypointX != 0 && waypointY != 0 && waypointZ != 0)
		{
			*(float*)((uintptr_t)playerObj + 0x38) = waypointX;
			*(float*)((uintptr_t)playerObj + 0x3C) = waypointY;
			*(float*)((uintptr_t)playerObj + 0x40) = waypointZ + 10.0f;  // Z Increase (teleport higher so player doesn't fall through ground)
		}
	}
}

void Pickup_Teleport(uintptr_t PickupCoords)
{
	uintptr_t playerObj = Get_Player_Object();
	float pickupX = 0.0f;
	float pickupY = 0.0f;
	float pickupZ = 0.0f;

	if (PickupCoords && playerObj)
	{
		// store pickup coordinates in variables
		pickupX = *(float*)((uintptr_t)PickupCoords - 0x4);
		pickupY = *(float*)((uintptr_t)PickupCoords + 0x0);
		pickupZ = *(float*)((uintptr_t)PickupCoords + 0x4);

		if (pickupX != 0 && pickupY != 0 && pickupZ != 0)
		{
			*(float*)((uintptr_t)playerObj + 0x38) = pickupX;
			*(float*)((uintptr_t)playerObj + 0x3C) = pickupY;
			*(float*)((uintptr_t)playerObj + 0x40) = pickupZ;
		}
	}
}


uintptr_t* time_Base = reinterpret_cast<uintptr_t*>(moduleBase + 0x4F83DF7);  // Hours (Clock)

void increase_Time_Of_Day()
{
	BYTE timeIncrement{ 1 };

	if (time_Base)
	{
		BYTE time_Value = *(BYTE*)(time_Base);

		if (time_Value <= 22)
		*(BYTE*)(time_Base) = time_Value + timeIncrement;
	}
}

void decrease_Time_Of_Day()
{
	BYTE timeIncrement{ 1 };

	if (time_Base)
	{
		BYTE time_Value = *(BYTE*)(time_Base);

		if (time_Value >= 1)
		*(BYTE*)(time_Base) = time_Value - timeIncrement;
	}
}

// Fix Vehicles (mostly even fixes car appearance, for bikes restores tires since their appearance can't be damaged and same for helicopter n boats
typedef void(__thiscall* _Fix_Vehicle)(uintptr_t vehicle);
_Fix_Vehicle Fix_Vehicle;

void Repair_Vehicle()
{
	uintptr_t vehicleBase = *reinterpret_cast<uintptr_t*>(moduleBase + 0x5247A80);
	if (vehicleBase)
	{
		uintptr_t vehClass = *reinterpret_cast<uintptr_t*>(vehicleBase + 0x0);

		if (vehClass == moduleBase + 0x040F74C0) // cars / helicopters
		{
			*(float*)(vehicleBase + 0x320) = 1000.0f;
			Fix_Vehicle(vehicleBase);
		}
		else if (vehClass == moduleBase + 0x040FAC80) // bikes
		{
			*(float*)(vehicleBase + 0x320) = 1000.0f;
			*(bool*)(vehicleBase + 0x47C) = 0;
			*(bool*)(vehicleBase + 0x47D) = 0;
		}
		else if (vehClass == moduleBase + 0x040FAB10) // boats
		{
			*(float*)(vehicleBase + 0x320) = 1000.0f;
		}
	}
}

// Vehicle Color Changer
typedef void(__fastcall* _Color_Changer)(uintptr_t cObj);
_Color_Changer Color_Changer;

void Change_VehicleColor(int selectedItem)
{
	uintptr_t vehicleBase = *reinterpret_cast<uintptr_t*>(moduleBase + 0x5247A80);
	if (vehicleBase)
	{
		//uintptr_t vehicleObject = *(uintptr_t*)(vehicleBase + 0x58);
		
		switch (selectedItem)
		{
		case 0:	// Purple
		{
			*(BYTE*)(vehicleBase + 0x290) = 5;
			*(BYTE*)(vehicleBase + 0x291) = 5;
			Color_Changer(vehicleBase);
			break;
		}
		case 1:	// Green
		{
			*(BYTE*)(vehicleBase + 0x290) = 46;
			*(BYTE*)(vehicleBase + 0x291) = 46;
			Color_Changer(vehicleBase);
			break;
		}
		case 2: // Yellow
		{
			*(BYTE*)(vehicleBase + 0x290) = 6;
			*(BYTE*)(vehicleBase + 0x291) = 6;
			Color_Changer(vehicleBase);
			break;
		}
		case 3:	// Gold
		{
			*(BYTE*)(vehicleBase + 0x290) = 35;
			*(BYTE*)(vehicleBase + 0x291) = 35;
			Color_Changer(vehicleBase);
			break;
		}
		case 4:	// Orange
		{
			*(BYTE*)(vehicleBase + 0x290) = 28;
			*(BYTE*)(vehicleBase + 0x291) = 28;
			Color_Changer(vehicleBase);
			break;
		}
		case 5:	// Salmon
		{
			*(BYTE*)(vehicleBase + 0x290) = 24;
			*(BYTE*)(vehicleBase + 0x291) = 24;
			Color_Changer(vehicleBase);
			break;
		}
		case 6:	// Cherry Red
		{
			*(BYTE*)(vehicleBase + 0x290) = 3;
			*(BYTE*)(vehicleBase + 0x291) = 3;
			Color_Changer(vehicleBase);
			break;
		}
		case 7:	// Red
		{
			*(BYTE*)(vehicleBase + 0x290) = 12;
			*(BYTE*)(vehicleBase + 0x291) = 12;
			Color_Changer(vehicleBase);
			break;
		}
		case 8:	// Blue
		{
			*(BYTE*)(vehicleBase + 0x290) = 2;
			*(BYTE*)(vehicleBase + 0x291) = 2;
			Color_Changer(vehicleBase);
			break;
		}
		case 9: // Bright Blue
		{
			*(BYTE*)(vehicleBase + 0x290) = 7;
			*(BYTE*)(vehicleBase + 0x291) = 7;
			Color_Changer(vehicleBase);
			break;
		}
		case 10: // Light Blue
		{
			*(BYTE*)(vehicleBase + 0x290) = 51;
			*(BYTE*)(vehicleBase + 0x291) = 51;
			Color_Changer(vehicleBase);
			break;
		}
		case 11: // Navy
		{
			*(BYTE*)(vehicleBase + 0x290) = 50;
			*(BYTE*)(vehicleBase + 0x291) = 50;
			Color_Changer(vehicleBase);
			break;
		}
		case 12: // Teal
		{
			*(BYTE*)(vehicleBase + 0x290) = 56;
			*(BYTE*)(vehicleBase + 0x291) = 56;
			Color_Changer(vehicleBase);
			break;
		}
		case 13: // Grey
		{
			*(BYTE*)(vehicleBase + 0x290) = 74;
			*(BYTE*)(vehicleBase + 0x291) = 74;
			Color_Changer(vehicleBase);
			break;
		}
		case 14: // Black
		{
			*(BYTE*)(vehicleBase + 0x290) = 70;
			*(BYTE*)(vehicleBase + 0x291) = 70;
			Color_Changer(vehicleBase);
			break;
		}
		case 15: // White
		{
			*(BYTE*)(vehicleBase + 0x290) = 1;
			*(BYTE*)(vehicleBase + 0x291) = 1;
			Color_Changer(vehicleBase);
			break;
		}
		}
	}
}

struct unknownStruct
{
	unsigned long field1_ = 0x34EE26;
	unsigned long field2_ = 0;
	unsigned char field3_ = 2;
	unsigned char field4_ = 0;
	unsigned char field5_ = 0;
	unsigned char field6_ = 0;
	unsigned long field7_ = 0xFFFFFFFF;
};

class Vector3
{
public:
	float X,Y,Z;

	Vector3(float x, float y, float z)
	{
		X = x;
		Y = y;
		Z = z;
	}
};

uintptr_t Get_Player_Object2()  // player only, so not vehicle+player
{
	return *(uintptr_t*)(moduleBase + 0x4E2A628);
}

enum VEHICLE_TYPE
{
	MOBILE_VEHICLE,
	BOAT,
	HELICOPTER = 3,
	BIKE = 5
};

enum VEHICLES
{
	LANDSTALKER = 130,
	IDAHO,
	STINGER,
	LINERUNNER,
	PERENNIAL,
	SENTINEL,
	RIO,
	FIRETRUCK,
	TRASHMASTER,
	STRETCH,
	MANANA,
	INFERNUS,
	VOODOO,
	PONY,
	MULE,
	CHEETAH,
	AMBULANCE,
	FBI_WASHINGTON,
	MOONBEAM,
	ESPERANTO,
	TAXI,
	WASHINGTON,
	BOBCAT,
	MR_WHOOPEE,
	BF_INJECTION,
	HUNTER,
	POLICE,
	ENFORCER,
	SECURICAR,
	BANSHEE,
	PREDATOR,
	BUS,
	RHINO,
	BARRACKS_OL,
	CUBAN_HERMES,
	POLICE_HELICOPTER,
	ANGEL,
	COACH,
	CABBIE,
	STALLION,
	RUMPO,
	RC_BANDIT,
	ROMEROS_HEARSE,
	PACKER,
	SENTINEL_XS,
	ADMIRAL,
	SQUALO,
	SEA_SPARROW,
	PIZZA_BOY,
	GANG_BURRITO,
	AIRTRAIN,
	DODO,
	SPEEDER,
	REEFER,
	TROPIC,
	FLATBED,
	YANKEE,
	CADDY,
	ZEBRA_CAB,
	TOP_FUN,
	SKIMMER,
	PCJ_600,
	FAGGIO,
	FREEWAY,
	RC_BARON,
	RC_RAIDER,
	GLENDALE,
	OCEANIC,
	SANCHEZ,
	SPARROW,
	PATRIOT,
	LOVE_FIST,
	COAST_GUARD,
	DINGHY,
	HERMES,
	SABRE,
	SABRE_TURBO,
	PHOENIX,
	WALTON,
	REGINA,
	COMET,
	DELUXO,
	BURRITO,
	SPAND_EXPRESS,
	MARQUIS,
	BAGGAGE_HANDLER,
	KAUFMAN_CAB,
	MAVERICK,
	VCN_MAVERICK,
	RANCHER,
	FBI_RANCHER,
	VIRGO,
	GREENWOOD,
	CUBAN_JETMAX,
	HOTRING_RACER,
	SANDKING,
	BLISTA_COMPACT,
	POLICE_MAVERICK,
	BOXVILLE,
	BENSON,
	MESA_GRANDE,
	RC_GOBLIN,
	HOTRING_RACER2,
	HOTRING_RACER3,
	BLOODRING_BANGER,
	BLOODRING_BANGER2,
	POLICE_CHEETAH
};

// Wanted Level
typedef void(__fastcall* _Wanted_Level)(uintptr_t wantedobj, int stars);
_Wanted_Level Wanted_Level;

// Vehicle Material Color Changer
typedef void(__fastcall* _Material_Color_Changer)(uintptr_t material, const unknownStruct& a2, const ImVec4& rgba);
_Material_Color_Changer Material_Color_Changer;

// Request Model
typedef void(__fastcall* _Request_Model)(int modelID, int a2, int a3);
_Request_Model Request_Model;
// Get Resource Pointer
//typedef uintptr_t(__thiscall* _Resource_Ptr)(uintptr_t a1);
//_Resource_Ptr Resource_Ptr;
// Load Requested Model
//typedef void(__fastcall* _Load_Requested_Model)(uintptr_t a1, bool a2);
//_Load_Requested_Model Load_Requested_Model;
// Load All Models Now
typedef void(__fastcall* _Load_Model_Now)();
_Load_Model_Now Load_Model_Now;
// Mark Model as no longer needed
typedef void(__fastcall* _Destroy_Model)(int modelID);
_Destroy_Model Destroy_Model;

		// call vehicle spawn functions //
// Get vehicle pointer
typedef uintptr_t(__fastcall* _Get_Vehicle_Pointer)();
_Get_Vehicle_Pointer Get_Vehicle_Pointer;
// Init_Vehicle_Model
typedef void(__thiscall* _Init_Vehicle_Model)(uintptr_t veh);
_Init_Vehicle_Model Init_Vehicle_Model;
// Vehicle Model Stuff
typedef void(__thiscall* _Vehicle_Model_Stuff)(uintptr_t veh_model);
_Vehicle_Model_Stuff Vehicle_Model_Stuff;
// Vehicle Model Stuff 2
typedef void(__fastcall* _Vehicle_Model_Stuff2)(uintptr_t veh_model, float transparency);
_Vehicle_Model_Stuff2 Vehicle_Model_Stuff2;
// Init Vehicle Physics
typedef void(__fastcall* _Init_Vehicle_Physics)(uintptr_t veh);
_Init_Vehicle_Physics Init_Vehicle_Physics;
		// call car spawn functions //
// Init CVehicle
typedef uintptr_t(__fastcall* _Init_CVehicle)(uintptr_t vehpointer, VEHICLES modelID, BYTE a3);  // a3 by default is 1
_Init_CVehicle Init_CVehicle;
// Update_CVehicle_Transform
typedef void(__fastcall* _Update_CVehicle_Transform)(uintptr_t veh_transform, float x_angle, float y_angle, float z_angle);
_Update_CVehicle_Transform Update_CVehicle_Transform;
		// call bike spawn functions //
// Init CBike
typedef uintptr_t(__fastcall* _Init_CBike)(uintptr_t vehpointer, VEHICLES modelID, BYTE a3);  // a3 by default is 1
_Init_CBike Init_CBike;
// Update CBike Transform
typedef void(__fastcall* _Update_CBike_Transform)(uintptr_t veh_transform, float x_angle, float y_angle, float z_angle);
_Update_CBike_Transform Update_CBike_Transform;
		// call boat spawn functions //
// Init CBoat
typedef uintptr_t(__fastcall* _Init_CBoat)(uintptr_t vehpointer, VEHICLES modelID, BYTE a3);  //a3 for boats it set to 2
_Init_CBoat Init_CBoat;
// Update CBoat Transform
typedef void(__fastcall* _Update_CBoat_Transform)(uintptr_t veh_pos, uintptr_t veh);
_Update_CBoat_Transform Update_CBoat_Transform;
// Init CHelicopter
typedef uintptr_t(__fastcall* _Init_CHelicopter)(uintptr_t vehpointer, VEHICLES modelID, BYTE a3);  //a3 for boats it set to 1
_Init_CHelicopter Init_CHelicopter;


void Set_Wanted(int stars_var)
{
	uintptr_t wanted_Object = mem::FindAddress(moduleBase + 0x4E2A628, { 0x898 });  // Wanted Object
	Wanted_Level(*(uintptr_t*)wanted_Object, stars_var);
}

void Create_Vehicle(VEHICLES vehicle)
{
	uintptr_t XVec_Ptr = mem::FindAddress(moduleBase + 0x4E2A200, { });
	uintptr_t YVec_Ptr = mem::FindAddress(moduleBase + 0x4E2A204, { });
	uintptr_t player = Get_Player_Object2();

	if (player && XVec_Ptr && YVec_Ptr)
	{
		float Cam_XVec = *(float*)(XVec_Ptr);
		float Cam_YVec = *(float*)(YVec_Ptr);

		Vector3 playerPos = *(Vector3*)((uintptr_t)player + 0x38);
		uintptr_t re_ptr = *reinterpret_cast<uintptr_t*>(moduleBase + 0x53A0EA8);

		Request_Model(vehicle, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Destroy_Model(vehicle);

		uintptr_t vehicle_info = *(uintptr_t*)(moduleBase + static_cast<long long>(vehicle) * 8 + 0x0517B170);
		if (vehicle_info)
		{
			VEHICLE_TYPE vehtype = *(VEHICLE_TYPE*)((uintptr_t)vehicle_info + 0x84);
			BYTE vehtype2 = *(BYTE*)((uintptr_t)vehicle_info + 0x3C);

			if (vehtype2 != 6)
			{
				if (uintptr_t veh = Get_Vehicle_Pointer())
				{
					if (Init_CVehicle(veh, vehicle, 1))
					{
						*(float*)((uintptr_t)veh + 0x38) = playerPos.X + Cam_YVec * 5.0f;
						*(float*)((uintptr_t)veh + 0x3C) = playerPos.Y + Cam_XVec * 5.0f * -1.0f;
						*(float*)((uintptr_t)veh + 0x40) = playerPos.Z + 4.0f;

						Update_CVehicle_Transform(veh + 0x8, 0, 0, 3.49f);

						*(int*)((uintptr_t)veh + 0x6C) &= -217;
						*(int*)((uintptr_t)veh + 0x6C) |= 32;

						uintptr_t vehclass = *(uintptr_t*)(veh);

						Init_Vehicle_Model = (_Init_Vehicle_Model)(*(uintptr_t*)(vehclass + 0x168));
						Init_Vehicle_Model(veh);

						uintptr_t vehmodel = *(uintptr_t*)(veh + 0x58);
						uintptr_t vehmodel_class = *(uintptr_t*)(vehmodel);

						Vehicle_Model_Stuff = (_Vehicle_Model_Stuff)(*(uintptr_t*)(vehmodel_class + 0x670));
						Vehicle_Model_Stuff(vehmodel);
						Vehicle_Model_Stuff2(vehmodel, 3.0f);
						Init_Vehicle_Physics(veh);

					}
				}
			}
			else
			{
				switch (vehtype)
				{
				case MOBILE_VEHICLE:
				{
					if (uintptr_t veh = Get_Vehicle_Pointer())
					{
						if (Init_CVehicle(veh, vehicle, 1))
						{
							*(float*)((uintptr_t)veh + 0x38) = playerPos.X + Cam_YVec * 5.0f;
							*(float*)((uintptr_t)veh + 0x3C) = playerPos.Y + Cam_XVec * 5.0f * -1.0f;
							*(float*)((uintptr_t)veh + 0x40) = playerPos.Z + 4.0f;

							Update_CVehicle_Transform(veh + 0x8, 0, 0, 3.49f);

							*(float*)((uintptr_t)veh + 0x38) = playerPos.X + Cam_YVec * 5.0f;
							*(float*)((uintptr_t)veh + 0x3C) = playerPos.Y + Cam_XVec * 5.0f * -1.0f;
							*(float*)((uintptr_t)veh + 0x40) = playerPos.Z + 4.0f;

							*(int*)((uintptr_t)veh + 0x6C) &= -217;
							*(int*)((uintptr_t)veh + 0x6C) |= 32;
							*(int*)((uintptr_t)veh + 0x358) = 1;

							uintptr_t vehclass = *(uintptr_t*)(veh);

							Init_Vehicle_Model = (_Init_Vehicle_Model)(*(uintptr_t*)(vehclass + 0x168));
							Init_Vehicle_Model(veh);

							uintptr_t vehmodel = *(uintptr_t*)(veh + 0x58);
							uintptr_t vehmodel_class = *(uintptr_t*)(vehmodel);

							Vehicle_Model_Stuff = (_Vehicle_Model_Stuff)(*(uintptr_t*)(vehmodel_class + 0x670));
							Vehicle_Model_Stuff(vehmodel);
							Vehicle_Model_Stuff2(vehmodel, 3.0f);
							Init_Vehicle_Physics(veh);
						}
					}
				}
				break;
				case BOAT:
				{
					if (uintptr_t veh = Get_Vehicle_Pointer())
					{
						if (Init_CBoat(veh, vehicle, 2))
						{
							*(float*)((uintptr_t)veh + 0x38) = playerPos.X + Cam_YVec * 5.0f;
							*(float*)((uintptr_t)veh + 0x3C) = playerPos.Y + Cam_XVec * 5.0f * -1.0f;
							*(float*)((uintptr_t)veh + 0x40) = playerPos.Z + 4.0f;

							Update_CBoat_Transform(veh + 0x38, veh);

							*(float*)((uintptr_t)veh + 0x38) = playerPos.X + Cam_YVec * 5.0f;
							*(float*)((uintptr_t)veh + 0x3C) = playerPos.Y + Cam_XVec * 5.0f * -1.0f;
							*(float*)((uintptr_t)veh + 0x40) = playerPos.Z + 4.0f;

							*(int*)((uintptr_t)veh + 0x6C) &= -217;
							*(int*)((uintptr_t)veh + 0x6C) |= 32;
							*(BYTE*)((uintptr_t)veh + 0x314) = 1;
							*(BYTE*)((uintptr_t)veh + 0x315) &= -9;
							*(WORD*)((uintptr_t)veh + 0x21E) = 0;
							*(float*)((uintptr_t)veh + 0x224) = 20.0f;
							*(BYTE*)((uintptr_t)veh + 0x228) = 20;

							uintptr_t vehclass = *(uintptr_t*)(veh);

							Init_Vehicle_Model = (_Init_Vehicle_Model)(*(uintptr_t*)(vehclass + 0x168));
							Init_Vehicle_Model(veh);

							uintptr_t vehmodel = *(uintptr_t*)(veh + 0x58);
							uintptr_t vehmodel_class = *(uintptr_t*)(vehmodel);

							Vehicle_Model_Stuff = (_Vehicle_Model_Stuff)(*(uintptr_t*)(vehmodel_class + 0x670));
							Vehicle_Model_Stuff(vehmodel);
							Vehicle_Model_Stuff2(vehmodel, 3.0f);
							Init_Vehicle_Physics(veh);
						}
					}
				}
				break;
				case HELICOPTER:
				{
					if (uintptr_t veh = Get_Vehicle_Pointer())
					{
						if (Init_CHelicopter(veh, vehicle, 1))
						{
							*(float*)((uintptr_t)veh + 0x38) = playerPos.X + Cam_YVec * 5.0f;
							*(float*)((uintptr_t)veh + 0x3C) = playerPos.Y + Cam_XVec * 5.0f * -1.0f;
							*(float*)((uintptr_t)veh + 0x40) = playerPos.Z + 4.0f;

							Update_CVehicle_Transform(veh + 0x8, 0, 0, 3.49f);

							*(float*)((uintptr_t)veh + 0x38) = playerPos.X + Cam_YVec * 5.0f;
							*(float*)((uintptr_t)veh + 0x3C) = playerPos.Y + Cam_XVec * 5.0f * -1.0f;
							*(float*)((uintptr_t)veh + 0x40) = playerPos.Z + 4.0f;

							*(int*)((uintptr_t)veh + 0x6C) &= -217;
							*(int*)((uintptr_t)veh + 0x6C) |= 32;

							BYTE value_ = *(BYTE*)((uintptr_t)veh + 0x315);
							value_ &= 239;
							value_ |= 40;
							*(BYTE*)((uintptr_t)veh + 0x315) = value_;

							*(BYTE*)((uintptr_t)veh + 0x400) = 0;
							*(BYTE*)((uintptr_t)veh + 0x423) = 0;

							uintptr_t vehclass = *(uintptr_t*)(veh);

							Init_Vehicle_Model = (_Init_Vehicle_Model)(*(uintptr_t*)(vehclass + 0x168));
							Init_Vehicle_Model(veh);

							uintptr_t vehmodel = *(uintptr_t*)(veh + 0x58);
							uintptr_t vehmodel_class = *(uintptr_t*)(vehmodel);

							Vehicle_Model_Stuff = (_Vehicle_Model_Stuff)(*(uintptr_t*)(vehmodel_class + 0x670));
							Vehicle_Model_Stuff(vehmodel);
							Vehicle_Model_Stuff2(vehmodel, 3.0f);
							Init_Vehicle_Physics(veh);
						}
					}
				}
				break;
				case BIKE:
				{
					if (uintptr_t veh = Get_Vehicle_Pointer())
					{
						if (Init_CBike(veh, vehicle, 1))
						{
							*(float*)((uintptr_t)veh + 0x38) = playerPos.X + Cam_YVec * 5.0f;
							*(float*)((uintptr_t)veh + 0x3C) = playerPos.Y + Cam_XVec * 5.0f * -1.0f;
							*(float*)((uintptr_t)veh + 0x40) = playerPos.Z + 4.0f;

							Update_CBike_Transform(veh + 0x8, 0, 0, 3.49f);

							*(float*)((uintptr_t)veh + 0x38) = playerPos.X + Cam_YVec * 5.0f;
							*(float*)((uintptr_t)veh + 0x3C) = playerPos.Y + Cam_XVec * 5.0f * -1.0f;
							*(float*)((uintptr_t)veh + 0x40) = playerPos.Z + 4.0f;

							*(int*)((uintptr_t)veh + 0x6C) &= -217;
							*(int*)((uintptr_t)veh + 0x6C) |= 32;

							uintptr_t vehclass = *(uintptr_t*)(veh);

							Init_Vehicle_Model = (_Init_Vehicle_Model)(*(uintptr_t*)(vehclass + 0x168));
							Init_Vehicle_Model(veh);

							uintptr_t vehmodel = *(uintptr_t*)(veh + 0x58);
							uintptr_t vehmodel_class = *(uintptr_t*)(vehmodel);

							Vehicle_Model_Stuff = (_Vehicle_Model_Stuff)(*(uintptr_t*)(vehmodel_class + 0x670));
							Vehicle_Model_Stuff(vehmodel);
							Vehicle_Model_Stuff2(vehmodel, 3.0f);
							Init_Vehicle_Physics(veh);
						}
					}
				}
				break;
				}
			}
		}
	}
}

enum WEAPONS
{
	//UNARMED,
	BRASS_KNUCKLES = 1,
	SCREWDRIVER,
	GOLF_CLUB,
	NITESTICK,
	KNIFE,
	BASEBALL_BAT,
	HAMMER,
	MEAT_CLEAVER,
	MACHETE,
	KATANA,
	CHAINSAW,
	GRENADE,
	REMOTE_GRENADE,
	TEARGAS,
	MOLOTOV_COCKTAIL,
	ROCKET,
	COLT_45,
	PYTHON,
	SHOTGUN,
	SPAZ_SHOTGUN,
	STUBBY_SHOTGUN,
	TEC9,
	UZI,
	INGRAM,
	MP5,
	M4,
	KRUGER,
	SNIPER_RIFLE,
	LASER_SNIPER,
	RPG,
	FLAME_THROWER,
	M60,
	MINIGUN,
	CAMERA = 36,
};

static int weaponEnumMap[] = {
	WEAPONS::BRASS_KNUCKLES, WEAPONS::SCREWDRIVER, WEAPONS::GOLF_CLUB, WEAPONS::NITESTICK, WEAPONS::KNIFE,
	WEAPONS::BASEBALL_BAT, WEAPONS::HAMMER, WEAPONS::MEAT_CLEAVER, WEAPONS::MACHETE, WEAPONS::KATANA,
	WEAPONS::CHAINSAW, WEAPONS::GRENADE, WEAPONS::REMOTE_GRENADE, WEAPONS::TEARGAS, WEAPONS::MOLOTOV_COCKTAIL,
	WEAPONS::ROCKET, WEAPONS::COLT_45, WEAPONS::PYTHON, WEAPONS::SHOTGUN, WEAPONS::SPAZ_SHOTGUN,
	WEAPONS::STUBBY_SHOTGUN, WEAPONS::TEC9, WEAPONS::UZI, WEAPONS::INGRAM, WEAPONS::MP5,
	WEAPONS::M4, WEAPONS::KRUGER, WEAPONS::SNIPER_RIFLE, WEAPONS::LASER_SNIPER, WEAPONS::RPG,
	WEAPONS::FLAME_THROWER, WEAPONS::M60, WEAPONS::MINIGUN, WEAPONS::CAMERA
};

// Give Weapon
typedef void(__fastcall* _Give_Weapon)(uintptr_t ped, WEAPONS ID, int ammo);
_Give_Weapon Give_Weapon;

void Grant_Player_Weapon(WEAPONS weapon)  // grants each individual weapon
{
	uintptr_t playerObj = Get_Player_Object2();  // player only gameObject
	//uintptr_t re_ptr = *reinterpret_cast<uintptr_t*>(moduleBase + 0x53A0EA8);

	if (playerObj)
	{
		switch (weapon)
		{
		//case UNARMED:
		//	Request_Model(-1, 1, 0);
		//	//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		//	Load_Model_Now();
		//	Give_Weapon(playerObj, UNARMED, 1);
		//	break;
		case BRASS_KNUCKLES:
			Request_Model(259, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, BRASS_KNUCKLES, 1);
			Destroy_Model(259);
			break;
		case SCREWDRIVER:
			Request_Model(260, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, SCREWDRIVER, 1);
			Destroy_Model(260);
			break;
		case GOLF_CLUB:
			Request_Model(261, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, GOLF_CLUB, 1);
			Destroy_Model(261);
			break;
		case NITESTICK:
			Request_Model(262, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, NITESTICK, 1);
			Destroy_Model(262);
			break;
		case KNIFE:
			Request_Model(263, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, KNIFE, 1);
			Destroy_Model(263);
			break;
		case BASEBALL_BAT:
			Request_Model(264, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, BASEBALL_BAT, 1);
			Destroy_Model(264);
			break;
		case HAMMER:
			Request_Model(265, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, HAMMER, 1);
			Destroy_Model(265);
			break;
		case MEAT_CLEAVER:
			Request_Model(266, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, MEAT_CLEAVER, 1);
			Destroy_Model(266);
			break;
		case MACHETE:
			Request_Model(267, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, MACHETE, 1);
			Destroy_Model(267);
			break;
		case KATANA:
			Request_Model(268, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, KATANA, 1);
			Destroy_Model(268);
			break;
		case CHAINSAW:
			Request_Model(269, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, CHAINSAW, 1);
			Destroy_Model(269);
			break;
		case GRENADE:
			Request_Model(270, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 10);
			Destroy_Model(270);
			break;
		case REMOTE_GRENADE:
			Request_Model(270, 1, 0);
			Request_Model(291, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 10);
			Destroy_Model(270);
			Destroy_Model(291);
			break;
		case TEARGAS:
			Request_Model(271, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 10);
			Destroy_Model(271);
			break;
		case MOLOTOV_COCKTAIL:
			Request_Model(272, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 10);
			Destroy_Model(272);
			break;
		case ROCKET:
			Request_Model(273, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 5);
			Destroy_Model(273);
			break;
		case COLT_45:
			Request_Model(274, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 100);
			Destroy_Model(274);
			break;
		case PYTHON:
			Request_Model(275, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 40);
			Destroy_Model(275);
			break;
		case SHOTGUN:
			Request_Model(277, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 50);
			Destroy_Model(277);
			break;
		case SPAZ_SHOTGUN:
			Request_Model(278, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 30);
			Destroy_Model(278);
			break;
		case STUBBY_SHOTGUN:
			Request_Model(279, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 25);
			Destroy_Model(279);
			break;
		case TEC9:
			Request_Model(281, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 150);
			Destroy_Model(281);
			break;
		case UZI:
			Request_Model(282, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 100);
			Destroy_Model(282);
			break;
		case INGRAM:
			Request_Model(283, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 100);
			Destroy_Model(283);
			break;
		case MP5:
			Request_Model(284, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 100);
			Destroy_Model(284);
			break;
		case M4:
			Request_Model(280, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 150);
			Destroy_Model(280);
			break;
		case KRUGER:
			Request_Model(276, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 120);
			Destroy_Model(276);
			break;
		case SNIPER_RIFLE:
			Request_Model(285, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 25);
			Destroy_Model(285);
			break;
		case LASER_SNIPER:
			Request_Model(286, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 21);
			Destroy_Model(286);
			break;
		case RPG:
			Request_Model(287, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 5);
			Destroy_Model(287);
			break;
		case FLAME_THROWER:
			Request_Model(288, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 200);
			Destroy_Model(288);
			break;
		case M60:
			Request_Model(289, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 500);
			Destroy_Model(289);
			break;
		case MINIGUN:
			Request_Model(290, 1, 0);
			Request_Model(294, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 500);
			Destroy_Model(290);
			Destroy_Model(294);
			break;
		case CAMERA:
			Request_Model(292, 1, 0);
			//Load_Requested_Model(Resource_Ptr(re_ptr), true);
			Load_Model_Now();
			Give_Weapon(playerObj, weapon, 100);
			Destroy_Model(292);
			break;
		default:
			break;
		}
	}
}

void PROFESSIONALTOOLS()
{

	uintptr_t playerObj = Get_Player_Object2();  // player only gameObject
	//uintptr_t re_ptr = *reinterpret_cast<uintptr_t*>(moduleBase + 0x53A0EA8);

	if (playerObj)
	{
		//Request_Model(-1, 1, 0);
		////Load_Requested_Model(Resource_Ptr(re_ptr), true);
		//Load_Model_Now();
		//Give_Weapon(playerObj, WEAPONS::UNARMED, 1);
		
		Request_Model(268, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::KATANA, 1);
		Destroy_Model(268);

		Request_Model(270, 1, 0);
		Request_Model(291, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::REMOTE_GRENADE, 10);
		Destroy_Model(270);
		Destroy_Model(291);

		Request_Model(275, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::PYTHON, 40);
		Destroy_Model(275);

		Request_Model(283, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::INGRAM, 100);
		Destroy_Model(283);

		Request_Model(280, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::M4, 150);
		Destroy_Model(280);

		Request_Model(279, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::STUBBY_SHOTGUN, 25);
		Destroy_Model(279);

		Request_Model(286, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::LASER_SNIPER, 21);
		Destroy_Model(286);

		Request_Model(287, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::RPG, 5);
		Destroy_Model(287);
	}
}

void NUTTERTOOLS()
{
	uintptr_t playerObj = Get_Player_Object2();  // player only gameObject
	//uintptr_t re_ptr = *reinterpret_cast<uintptr_t*>(moduleBase + 0x53A0EA8);

	if (playerObj)
	{
		//Request_Model(-1, 1, 0);
		////Load_Requested_Model(Resource_Ptr(re_ptr), true);
		//Load_Model_Now();
		//Give_Weapon(playerObj, WEAPONS::UNARMED, 1);
		
		Request_Model(269, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::CHAINSAW, 1);
		Destroy_Model(269);

		Request_Model(270, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::GRENADE, 10);
		Destroy_Model(270);

		Request_Model(275, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::PYTHON, 40);
		Destroy_Model(275);

		Request_Model(284, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::MP5, 100);
		Destroy_Model(284);

		Request_Model(280, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::M4, 150);
		Destroy_Model(280);

		Request_Model(278, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::SPAZ_SHOTGUN, 30);
		Destroy_Model(278);

		Request_Model(286, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::LASER_SNIPER, 21);
		Destroy_Model(286);

		Request_Model(290, 1, 0);
		Request_Model(294, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::MINIGUN, 500);
		Destroy_Model(290);
		Destroy_Model(294);
	}
}

void THUGSTOOLS()
{
	uintptr_t playerObj = Get_Player_Object2();  // player only gameObject
	//uintptr_t re_ptr = *reinterpret_cast<uintptr_t*>(moduleBase + 0x53A0EA8);

	if (playerObj)
	{
		Request_Model(259, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::BRASS_KNUCKLES, 1);
		Destroy_Model(259);

		Request_Model(264, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::BASEBALL_BAT, 1);
		Destroy_Model(264);

		Request_Model(272, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::MOLOTOV_COCKTAIL, 10);
		Destroy_Model(272);

		Request_Model(274, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::COLT_45, 100);
		Destroy_Model(274);

		Request_Model(281, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::TEC9, 150);
		Destroy_Model(281);

		Request_Model(276, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::KRUGER, 120);
		Destroy_Model(276);

		Request_Model(277, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::SHOTGUN, 50);
		Destroy_Model(277);

		Request_Model(285, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::SNIPER_RIFLE, 25);
		Destroy_Model(285);

		Request_Model(288, 1, 0);
		//Load_Requested_Model(Resource_Ptr(re_ptr), true);
		Load_Model_Now();
		Give_Weapon(playerObj, WEAPONS::FLAME_THROWER, 200);
		Destroy_Model(288);
	}
}

void Change_Weather(int selectedItem3)
{
	int* weather_ptr1 = reinterpret_cast<int*>(moduleBase + 0x518C6FC);
	int* weather_ptr2 = reinterpret_cast<int*>(moduleBase + 0x5188D1C);
	int* weather_ptr3 = reinterpret_cast<int*>(moduleBase + 0x5188D20);
		
	if (weather_ptr1 && weather_ptr2 && weather_ptr3)
	{
		switch (selectedItem3)
		{
		case 0:  // Clear
			*weather_ptr1 = 4;
			*weather_ptr2 = 4;
			*weather_ptr3 = 4;
			break;
		case 1:  // Overcast
			*weather_ptr1 = 1;
			*weather_ptr2 = 1;
			*weather_ptr3 = 1;
			break;
		case 2:  // Rain/Lightning
			*weather_ptr1 = 2;
			*weather_ptr2 = 2;
			*weather_ptr3 = 2;
			break;
		case 3:  // Fog
			*weather_ptr1 = 3;
			*weather_ptr2 = 3;
			*weather_ptr3 = 3;
			break;
		case 4:  // Hurricane
			*weather_ptr1 = 5;
			*weather_ptr2 = 5;
			*weather_ptr3 = 5;
			break;
		}
	}
}

//HWND Get_Game_HWND()
//{
//	HWND hwnd_ret = *(HWND*)((uintptr_t)moduleBase + 0x53711D0);
//	if (hwnd_ret)
//	{
//		hwnd_ret = *(HWND*)((uintptr_t)hwnd_ret + 0x48);
//		if (hwnd_ret)
//		{
//			hwnd_ret = *(HWND*)((uintptr_t)hwnd_ret + 0x928);
//			hwnd_ret = *(HWND*)((uintptr_t)hwnd_ret + 0x28);
//			return hwnd_ret;
//		}
//	}
//	return NULL;
//}

// Setup | Hook into rendering process of DirectX | Retrieve function pointer to 'present' function which is used for DirectX apps
typedef long(__stdcall* present)(IDXGISwapChain*, UINT, UINT);
typedef HRESULT(__stdcall* ResizeBuffers)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT); //New
present p_present;
present p_present_target;
ResizeBuffers p_resizebuffers; //New
ResizeBuffers p_resizebuffers_target; //New
HWND window = NULL;
bool get_present_pointer()
{
	// ASI loading can happen before the game has a foreground window.
	// Use an owned, hidden window only to discover the DXGI implementation.
	WNDCLASSEXW probeClass{};
	probeClass.cbSize = sizeof(probeClass);
	probeClass.lpfnWndProc = DefWindowProcW;
	probeClass.hInstance = dll_handle;
	probeClass.lpszClassName = L"ImGuiTrainer_DX11Probe";
	if (!TRAINER_LOG_WIN32("RegisterClassExW", RegisterClassExW(&probeClass)))
		return false;

	HWND probeWindow = TRAINER_LOG_WIN32("CreateWindowExW", CreateWindowExW(0, probeClass.lpszClassName, L"",
		WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, nullptr, nullptr, dll_handle, nullptr));
	if (!probeWindow)
	{
		UnregisterClassW(probeClass.lpszClassName, dll_handle);
		return false;
	}

	DXGI_SWAP_CHAIN_DESC sd{};
	sd.BufferCount = 2;
	sd.BufferDesc.Width = 100;
	sd.BufferDesc.Height = 100;
	sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.OutputWindow = probeWindow;
	sd.SampleDesc.Count = 1;
	sd.Windowed = TRUE;
	sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
	TrainerLog::Window(sd.OutputWindow, "DX11 discovery window", false);

	IDXGISwapChain* swap_chain = nullptr;
	ID3D11Device* device = nullptr;
	const D3D_FEATURE_LEVEL feature_levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
	const HRESULT result = TRAINER_LOG_STATUS("D3D11CreateDeviceAndSwapChain", D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE,
		nullptr, 0, feature_levels, 2, D3D11_SDK_VERSION, &sd, &swap_chain, &device,
		nullptr, nullptr));
	const bool ready = SUCCEEDED(result) && swap_chain && device;
	if (ready)
	{
		void** p_vtable = *reinterpret_cast<void***>(swap_chain);
		p_present_target = reinterpret_cast<present>(p_vtable[8]);
		p_resizebuffers_target = reinterpret_cast<ResizeBuffers>(p_vtable[13]);
	}
	if (swap_chain) swap_chain->Release();
	if (device) device->Release();
	DestroyWindow(probeWindow);
	UnregisterClassW(probeClass.lpszClassName, dll_handle);
	return ready;
}

void SetupGameHooks()
{
    TrainerLog::Write("Installing existing game hooks.");
    TrainerLog::Flush();
	// Godmode cheat hook
	uintptr_t module_address0 = moduleBase + 0x113B5A0;
	JumpBack0 = module_address0 + 15; // Address + length
	TRAINER_LOG_BOOL("Far_Hook Godmode", Far_Hook((void*)module_address0, (void*)Godmode, 15));
	
	// Super Damage / One Hit Kill cheat hook
	uintptr_t module_address1 = moduleBase + 0x113B5AF;
	JumpBack1 = module_address1 + 19; // Address + length
	TRAINER_LOG_BOOL("Far_Hook OneHitKill", Far_Hook((void*)module_address1, (void*)OneHitKill, 19));
	
	// Wanted (top of function) cheat hook
	uintptr_t module_address2 = moduleBase + 0x10DAF80;
	JumpBack2 = module_address2 + 15; // Address + length
	TRAINER_LOG_BOOL("Far_Hook wanted1", Far_Hook((void*)module_address2, (void*)wanted1, 15));
	// wanted level call
	Wanted_Level = (_Wanted_Level)(moduleBase + 0x10DB110);
	
	// Free Mouse Cursor hook
	uintptr_t module_address3 = moduleBase + 0x1BE75E0;
	JumpBack3 = module_address3 + 15; // Address + length
	TRAINER_LOG_BOOL("Far_Hook FreeCursor", Far_Hook((void*)module_address3, (void*)FreeCursor, 15));

	// Infinite Ammo cheat hook
	uintptr_t module_address4 = moduleBase + 0x11F88DD;
	JumpBack4 = module_address4 + 17; // Address + length
	TRAINER_LOG_BOOL("Far_Hook InfiniteAmmo", Far_Hook((void*)module_address4, (void*)InfiniteAmmo, 17));

	// Freeze Mission Timer cheat hook
	uintptr_t module_address5 = moduleBase + 0x10A43D6;
	JumpBack5 = module_address5 + 18; // Address + length
	TRAINER_LOG_BOOL("Far_Hook MissionTimer", Far_Hook((void*)module_address5, (void*)MissionTimer, 18));
	
	// Pickup Coords (Hidden packages, rampage, bribes etc.)
	uintptr_t module_address6 = moduleBase + 0x103F117;
	JumpBack6 = module_address6 + 14; // Address + length
	TRAINER_LOG_BOOL("Far_Hook PickupCoords", Far_Hook((void*)module_address6, (void*)PickupCoords, 14));

	// Automatic Vehicle Fly rotation hook
	uintptr_t module_address7 = moduleBase + 0x10B8CB0;
	JumpBack7 = module_address7 + 15; // Address + length
	TRAINER_LOG_BOOL("Far_Hook VehicleFlyRotation", Far_Hook((void*)module_address7, (void*)VehicleFlyRotation, 15));

	// get Waypoints cheat hook
	uintptr_t module_address8 = moduleBase + 0x11F0889;
	JumpBack8 = module_address8 + 20; // Address + length
	TRAINER_LOG_BOOL("Far_Hook Waypoints", Far_Hook((void*)module_address8, (void*)Waypoints, 20));

	// For calling functions from the Main Thread hook
	uintptr_t module_address9 = moduleBase + 0x10BCEA0;
	JumpBack9 = module_address9 + 14; // Address + length
	TRAINER_LOG_BOOL("Far_Hook MainThread3", Far_Hook((void*)module_address9, (void*)MainThread3, 14));

	// Can't Fall Off Bike hook
	uintptr_t module_address10 = moduleBase + 0x11BDC49;
	JumpBack10 = module_address10 + 18; // Address + length
	TRAINER_LOG_BOOL("Far_Hook AlwaysOnBike", Far_Hook((void*)module_address10, (void*)AlwaysOnBike, 18));

	// Repair Vehicle call
	Fix_Vehicle = (_Fix_Vehicle)(moduleBase + 0x11B8730);
	// Vehicle Color Changer call
	Color_Changer = (_Color_Changer)(moduleBase + 0x11E2F50);
	// Vehicle Material Color Changer call
	Material_Color_Changer = (_Material_Color_Changer)(moduleBase + 0x31B72D0);

	// Request Model call
	Request_Model = (_Request_Model)(moduleBase + 0x1182A50);
	// Get Resource Pointer
	/*uintptr_t func1 = *(uintptr_t*)(moduleBase + 0x0404FE68 + 0x158);
	Resource_Ptr = (_Resource_Ptr)(func1);*/
	// Load Requested Model call
	/*Load_Requested_Model = (_Load_Requested_Model)(moduleBase + 0x348A4C0);*/
	// Load All Models Now call
	Load_Model_Now = (_Load_Model_Now)(moduleBase + 0x11845A0);
	// Give Weapon call
	Give_Weapon = (_Give_Weapon)(moduleBase + 0x11070A0);
	// Mark Model as no longer needed call
	Destroy_Model = (_Destroy_Model)(moduleBase + 0x1185BB0);
	
			// call vehicle spawn functions //
	// get vehicle pointer
	Get_Vehicle_Pointer = (_Get_Vehicle_Pointer)(moduleBase + 0x11DB5B0);
	// Init_Vehicle_Model
	Init_Vehicle_Model = (_Init_Vehicle_Model)(moduleBase + 0);
	// Vehicle Model Stuff
	Vehicle_Model_Stuff = (_Vehicle_Model_Stuff)(moduleBase + 0);
	// Vehicle Model Stuff 2
	Vehicle_Model_Stuff2 = (_Vehicle_Model_Stuff2)(moduleBase + 0xB19570);
	// Init Vehicle Physics
	Init_Vehicle_Physics = (_Init_Vehicle_Physics)(moduleBase + 0x10DBFA0);

	// Car //
	// Init CVehicle
	Init_CVehicle = (_Init_CVehicle)(moduleBase + 0x11A7D20);
	// Update_CVehicle_Transform
	Update_CVehicle_Transform = (_Update_CVehicle_Transform)(moduleBase + 0x102DD30);

	// Bike //
	// Init CBike
	Init_CBike = (_Init_CBike)(moduleBase + 0x11BC8A0);
	// Update CBike Transform
	Update_CBike_Transform = (_Update_CBike_Transform)(moduleBase + 0xAC7B80);

	// Boat //
	// Init CBoat
	Init_CBoat = (_Init_CBoat)(moduleBase + 0x11C88C0);
	// Update CBoat Transform
	Update_CBoat_Transform = (_Update_CBoat_Transform)(moduleBase + 0x1066940);

	// Helicopter //
	Init_CHelicopter = (_Init_CHelicopter)(moduleBase + 0x11D39D0);

	
	//window = Get_Game_HWND();
}

// ImGui event handling | message handling | allows interaction with the window's message loop
WNDPROC oWndProc;
extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
LRESULT __stdcall WndProc(const HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	static bool ctrlKeyPressed = false;
	static bool F2Pressed = false;
	static bool F3Pressed = false;
	static bool F4Pressed = false;
	static bool F5Pressed = false;

	/*if (show == WM_KEYDOWN)
	{
		if (wParam == VK_INSERT)
		{
			show = !show;
		}
	}*/

	ImGui_ImplWin32_WndProcHandler(hWnd, uMsg, wParam, lParam);
	LRESULT captureResult = 0;
	if (TrainerInputCapture::FilterWindowMessage(show, hWnd, uMsg, wParam, lParam, captureResult))
	    return captureResult;

	if (show)
	{
		switch (uMsg)
		{
			case WM_KEYDOWN:
			{
				return 0;
			}

			case WM_LBUTTONDOWN:
			{
				return 0;
			}

			case WM_LBUTTONUP:
			{
				return 0;
			}

			case WM_LBUTTONDBLCLK:
			{
				return 0;
			}

			case WM_RBUTTONDOWN:
			{
				return 0;
			}

			case WM_RBUTTONUP:
			{
				return 0;
			}

			case WM_RBUTTONDBLCLK:
			{
				return 0;
			}

			case WM_MOUSEWHEEL:
			{
				return 0;
			}

			case WM_MOUSEMOVE:
			{
				return 0;
			}

			case WM_INPUT:
			{
				return 0;
			}
		}
	}
	else
	{
		switch (uMsg)
		{
			case WM_KEYDOWN:
			{
				if (wParam == VK_CONTROL)
				{
					ctrlKeyPressed = true;
				}
				else if (ctrlKeyPressed)
				{
					if (wParam == VK_F2)
					{
						SaveLocation();

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
					else if (wParam == VK_F3)
					{
						LoadLocation();

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
					else if (wParam == VK_F4)
					{
						UndoLocation();

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
					else if (wParam == VK_F5)
					{
						WaypointTeleport();

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
				}
			}
			break;

			case WM_KEYUP:
			{
				if (wParam == VK_CONTROL)
				{
					ctrlKeyPressed = false;
				}
				else if (wParam == VK_F2)
				{
					F2Pressed = false;
				}
				else if (wParam == VK_F3)
				{
					F3Pressed = false;
				}
				else if (wParam == VK_F4)
				{
					F4Pressed = false;
				}
				else if (wParam == VK_F5)
				{
					F5Pressed = false;
				}
				break;
			}
		}
	}

	const auto result = CallWindowProc(oWndProc, hWnd, uMsg, wParam, lParam);
	return result;
}

//void InputHandler()
//{
//	for (int i = 0; i < 5; i++) {
//		ImGui::GetIO().MouseDown[i] = false;
//	}
//
//	int Button = -1;
//	if (GetAsyncKeyState(VK_LBUTTON)) {
//		Button = 0;
//	}
//
//	if (Button != -1) {
//		ImGui::GetIO().MouseDown[Button] = true;
//	}
//}

// to align ImGui text
void align_text(const char* text, float width_avail, float padding = 0)
{
	ImVec2 size = ImGui::CalcTextSize(text);
	ImGui::SameLine(((width_avail / 1.1f) - (size.x / 1.1f)) + padding);
	ImGui::Text(text);
}

static void HelpMarker(const char* desc)
{
	ImGui::TextDisabled("(?)");
	if (ImGui::BeginItemTooltip())
	{
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * 35.0f);
		ImGui::TextUnformatted(desc);
		ImGui::PopTextWrapPos();
		ImGui::EndTooltip();
	}
}

void PlayToggleSound(bool toggle)
{
	if (toggle)
		PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
	else
		PlaySoundA(MAKEINTRESOURCEA(101), dll_handle, SND_RESOURCE | SND_ASYNC);
}

static FontManager fontManager(nameFont, nameFontSize);

WEAPONS weapontogive = BRASS_KNUCKLES;
VEHICLES vehicletospawn = LANDSTALKER;
__declspec(align(32)) ImVec4 primary_color(0, 0, 0, 0);
__declspec(align(32)) ImVec4 secondary_color(0, 0, 0, 0);
int selected_veh_color = 0;
int giveweapon_counter{};
int giveweapon_counter2{};
int giveweapon_counter3{};
int giveweapon_counter4{};
int spawnvehicle_counter{};
int primary_material_counter{};
int secondary_material_counter{};
int veh_colorchange_counter{};

// Prepares for rendering | initializes ImGui | intercept rendering calls, handle ImGui rendering
bool init = false;

ID3D11Device* p_device = NULL;
ID3D11DeviceContext* p_context = NULL;
ID3D11RenderTargetView* mainRenderTargetView = NULL;

static long __stdcall detour_present(IDXGISwapChain* p_swap_chain, UINT sync_interval, UINT flags)
{
    TrainerLog::Callback();
	if (flags & DXGI_PRESENT_TEST)
		return TRAINER_LOG_STATUS("Original Present", p_present(p_swap_chain, sync_interval, flags));

	if (!init)
	{
		if (SUCCEEDED(TRAINER_LOG_STATUS("p_swap_chain->GetDevice", p_swap_chain->GetDevice(__uuidof(ID3D11Device), (void**)&p_device))))
		{
			p_device->GetImmediateContext(&p_context);
			DXGI_SWAP_CHAIN_DESC sd{};
			DWORD windowProcess = 0;
			const HRESULT descResult = TRAINER_LOG_STATUS("p_swap_chain->GetDesc", p_swap_chain->GetDesc(&sd));
			if (SUCCEEDED(descResult)) GetWindowThreadProcessId(sd.OutputWindow, &windowProcess);
			if (FAILED(descResult) || !IsWindow(sd.OutputWindow) || windowProcess != GetCurrentProcessId())
			{
				if (p_context) { p_context->Release(); p_context = nullptr; }
				p_device->Release(); p_device = nullptr;
				return TRAINER_LOG_STATUS("Original Present", p_present(p_swap_chain, sync_interval, flags));
			}
			window = sd.OutputWindow;
			TrainerLog::Window(window);



			oWndProc = (WNDPROC)TRAINER_LOG_WIN32("SetWindowLongPtr", SetWindowLongPtr(window, GWLP_WNDPROC, (LONG_PTR)WndProc));
			ImGui::CreateContext();
			ImGuiIO& io = ImGui::GetIO();
			fontManager.LoadFont(io);
			io.ConfigFlags = ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;

			TRAINER_LOG_BOOL("ImGui_ImplWin32_Init", ImGui_ImplWin32_Init(window));
			TRAINER_LOG_BOOL("ImGui_ImplDX11_Init", ImGui_ImplDX11_Init(p_device, p_context));
			init = true;
			TrainerLog::Write("ImGui renderer initialization completed; window valid=%s.", IsWindow(window) ? "yes" : "no");
			TrainerLog::Flush();
		}
		else
			return TRAINER_LOG_STATUS("Original Present", p_present(p_swap_chain, sync_interval, flags));
	}
	
	// Hotkeys //
	if (GetAsyncKeyState(VK_INSERT) & 0x8000) {
		if (!insertLast) {
			show = !show;
			TrainerLog::Menu(show);
			insertLast = true;
		}
	}
	else {
		insertLast = false;
	}
		
	if (!(GetAsyncKeyState(VK_MENU) & 0x8000))
	{
		if (GetAsyncKeyState(VK_NUMPAD0) & 0x8000) {
			if (!num0Last) {
				Godmode_flag = !Godmode_flag;  // Godmode hotkey

				PlayToggleSound(Godmode_flag);
				num0Last = true;
			}
		}
		else {
			num0Last = false;
		}
	}
	else {
		num0Last = false;
	}

	if (!(GetAsyncKeyState(VK_MENU) & 0x8000))
	{
		if (GetAsyncKeyState(VK_NUMPAD1) & 0x8000) {
			if (!num1Last) {
				ohk_flag = !ohk_flag;  // Super Damage / One Hit Kill hotkey

				PlayToggleSound(ohk_flag);
				num1Last = true;
			}
		}
		else {
			num1Last = false;
		}
	}
	else {
		num1Last = false;
	}

	if (stamina_flag)
	{
		uintptr_t stamina_ptr = mem::FindAddress(moduleBase + 0x4E2A628, { 0x8AC });
		uintptr_t max_stamina_ptr = mem::FindAddress(moduleBase + 0x4E2A628, { 0x8B0 });
		if (stamina_ptr && max_stamina_ptr)  // check if null ptr
		{
			*(float*)((uintptr_t)stamina_ptr) = *(float*)max_stamina_ptr;
		}
	}

	if (!(GetAsyncKeyState(VK_MENU) & 0x8000))
	{
		if (GetAsyncKeyState(VK_NUMPAD2) & 0x8000) {
			if (!num2Last) {
				uintptr_t stamina_ptr = mem::FindAddress(moduleBase + 0x4E2A628, { 0x8AC });
				if (stamina_ptr)  // check if null ptr
				{
					staminaValue = *(float*)((uintptr_t)stamina_ptr);
				}

				stamina_flag = !stamina_flag;  // Infinite Stamina hotkey

				PlayToggleSound(stamina_flag);
				num2Last = true;
			}
		}
		else {
			num2Last = false;
		}
	}
	else {
		num2Last = false;
	}
		
	if (wanted_flag)  // used to freeze wanted
	{
		uintptr_t wanted_level_ptr = mem::FindAddress(moduleBase + 0x4E2A628, { 0x898, 0x20 });  // Wanted Level stars
		uintptr_t chaos_meter_ptr = mem::FindAddress(moduleBase + 0x4E2A628, { 0x898, 0x0 });  // Chaos Meter
		if (wanted_level_ptr && chaos_meter_ptr)  // check if null ptr
		{
			*(DWORD*)((uintptr_t)wanted_level_ptr) = wantedLevel;
			*(DWORD*)((uintptr_t)chaos_meter_ptr) = chaosLevel;
		}
	}

	if (!(GetAsyncKeyState(VK_MENU) & 0x8000))
	{
		if (GetAsyncKeyState(VK_NUMPAD3) & 0x8000) {
			if (!num3Last) {
				uintptr_t wanted_level_ptr = mem::FindAddress(moduleBase + 0x4E2A628, { 0x898, 0x20 });  // Wanted Level stars
				uintptr_t chaos_meter_ptr = mem::FindAddress(moduleBase + 0x4E2A628, { 0x898, 0x0 });  // Chaos Meter
				if (wanted_level_ptr && chaos_meter_ptr)
				{
					wantedLevel = *(DWORD*)((uintptr_t)wanted_level_ptr);
					chaosLevel = *(DWORD*)((uintptr_t)chaos_meter_ptr);
				}

				wanted_flag = !wanted_flag;  // Freeze Wanted Level hotkey

				PlayToggleSound(wanted_flag);
				num3Last = true;
			}
		}
		else {
			num3Last = false;
		}
	}
	else {
		num3Last = false;
	}

	if (!(GetAsyncKeyState(VK_MENU) & 0x8000))
	{
		if (GetAsyncKeyState(VK_NUMPAD4) & 0x8000) {
			if (!num4Last) {
				timer1_flag = !timer1_flag;  // Freeze Mission Timer hotkey

				PlayToggleSound(timer1_flag);
				num4Last = true;
			}
		}
		else {
			num4Last = false;
		}
	}
	else {
		num4Last = false;
	}

	if (!(GetAsyncKeyState(VK_MENU) & 0x8000))
	{
		if (GetAsyncKeyState(VK_NUMPAD5) & 0x8000) {
			if (!num5Last) {
				ammo_flag = !ammo_flag;  // Infinite Ammo hotkey

				PlayToggleSound(ammo_flag);
				num5Last = true;
			}
		}
		else {
			num5Last = false;
		}
	}
	else {
		num5Last = false;
	}

	if (!(GetAsyncKeyState(VK_MENU) & 0x8000))
	{
		if (GetAsyncKeyState(VK_NUMPAD6) & 0x8000) {
			if (!num6Last) {
				pSpeed_Flag = !pSpeed_Flag;  // Player Speed hotkey

				PlayToggleSound(pSpeed_Flag);
				num6Last = true;
			}
		}
		else {
			num6Last = false;
		}
	}
	else {
		num6Last = false;
	}

	if (!(GetAsyncKeyState(VK_MENU) & 0x8000))
	{
		if (GetAsyncKeyState(VK_NUMPAD7) & 0x8000) {
			if (!num7Last) {
				vSpeed_Flag = !vSpeed_Flag;  // Vehicle Speed hotkey

				PlayToggleSound(vSpeed_Flag);
				num7Last = true;
			}
		}
		else {
			num7Last = false;
		}
	}
	else {
		num7Last = false;
	}

	if (!(GetAsyncKeyState(VK_MENU) & 0x8000))
	{
		if (GetAsyncKeyState(VK_NUMPAD8) & 0x8000) {
			if (!num8Last) {
				Repair_Vehicle();  // Repair Vehicle hotkey

				PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
				num8Last = true;
			}
		}
		else {
			num8Last = false;
		}
	}
	else {
		num8Last = false;
	}

	if (vehicleHP_flag)
	{
		uintptr_t vehicleBase = *reinterpret_cast<uintptr_t*>(moduleBase + 0x5247A80);
		if (vehicleBase)
		{
			uintptr_t vehClass = *reinterpret_cast<uintptr_t*>(vehicleBase + 0x0);

			if (vehClass == moduleBase + 0x040F74C0) // cars/helicopters
			{
				*(float*)(vehicleBase + 0x320) = 1000.0f;
				*(bool*)(vehicleBase + 0x3E5) = 0;
				*(bool*)(vehicleBase + 0x3E6) = 0;
				*(bool*)(vehicleBase + 0x3E7) = 0;
				*(bool*)(vehicleBase + 0x3E8) = 0;
			}
			else if (vehClass == moduleBase + 0x040FAC80) // bikes
			{
				*(float*)(vehicleBase + 0x320) = 1000.0f;
				*(bool*)(vehicleBase + 0x47C) = 0;
				*(bool*)(vehicleBase + 0x47D) = 0;
			}
			else if (vehClass == moduleBase + 0x040FAB10) // boats
			{
				*(float*)(vehicleBase + 0x320) = 1000.0f;
			}
		}
	}

	if (!(GetAsyncKeyState(VK_MENU) & 0x8000))
	{
		if (GetAsyncKeyState(VK_NUMPAD9) & 0x8000) {
			if (!num9Last) {
				uintptr_t vehicleHP_ptr = mem::FindAddress(moduleBase + 0x5247A80, { 0x320 });
				if (vehicleHP_ptr)
				{
					vehicleHP = *(float*)((uintptr_t)vehicleHP_ptr);
				}

				vehicleHP_flag = !vehicleHP_flag;  // Infinite Vehicle Health hotkey

				PlayToggleSound(vehicleHP_flag);
				num9Last = true;
			}
		}
		else {
			num9Last = false;
		}
	}
	else {
		num9Last = false;
	}
	
	if (time_Flag)
	{
		if (GetAsyncKeyState(VK_F6) & 0x8000) {
			if (!f6Last) {
				increase_Time_Of_Day();  // Increase Time hotkey

				PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
				f6Last = true;
			}
		}
		else {
			f6Last = false;
		}
		if (GetAsyncKeyState(VK_F7) & 0x8000) {
			if (!f7Last) {
				decrease_Time_Of_Day();  // Increase Time hotkey

				PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
				f7Last = true;
			}
		}
		else {
			f7Last = false;
		}
	}
	else {
		f6Last = false;
		f7Last = false;
	}



	fontManager.UpdateFont(ImGui::GetIO());
	ImGui_ImplDX11_NewFrame();
	TrainerNavigation::Configure(show, window);
	ImGui_ImplWin32_NewFrame();
	// Refresh the actual presented buffer, including Proton/fullscreen changes.
	ID3D11Texture2D* currentBackBuffer = nullptr;
	HRESULT renderTargetResult = TRAINER_LOG_STATUS("p_swap_chain->GetBuffer", p_swap_chain->GetBuffer(0, __uuidof(ID3D11Texture2D),
		reinterpret_cast<void**>(&currentBackBuffer)));
	if (FAILED(renderTargetResult) || !currentBackBuffer)
		return TRAINER_LOG_STATUS("Original Present", p_present(p_swap_chain, sync_interval, flags));

	D3D11_TEXTURE2D_DESC backBufferDesc{};
	currentBackBuffer->GetDesc(&backBufferDesc);
	renderTargetResult = TRAINER_LOG_STATUS("p_device->CreateRenderTargetView", p_device->CreateRenderTargetView(currentBackBuffer, nullptr, &mainRenderTargetView));
	currentBackBuffer->Release();
	if (FAILED(renderTargetResult) || !mainRenderTargetView)
		return TRAINER_LOG_STATUS("Original Present", p_present(p_swap_chain, sync_interval, flags));

	// Keep layout and mouse coordinates in the same space as this backbuffer.
	ImGuiIO& renderIO = ImGui::GetIO();
	const ImVec2 windowDisplaySize = renderIO.DisplaySize;
	renderIO.DisplaySize = ImVec2(static_cast<float>(backBufferDesc.Width), static_cast<float>(backBufferDesc.Height));
	renderIO.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
	if (windowDisplaySize.x > 0.0f && windowDisplaySize.y > 0.0f)
	{
		const float scaleX = renderIO.DisplaySize.x / windowDisplaySize.x;
		const float scaleY = renderIO.DisplaySize.y / windowDisplaySize.y;
		// Convert each raw Win32 event once, even when ImGui defers its processing.
		static unsigned int lastScaledMouseEvent = 0;
		for (ImGuiInputEvent& event : ImGui::GetCurrentContext()->InputEventsQueue)
		{
			if (event.Type == ImGuiInputEventType_MousePos && event.EventId > lastScaledMouseEvent)
			{
				if (event.MousePos.PosX > -FLT_MAX && event.MousePos.PosY > -FLT_MAX)
				{
					event.MousePos.PosX *= scaleX;
					event.MousePos.PosY *= scaleY;
				}
				lastScaledMouseEvent = event.EventId;
			}
		}
	}

	ImGui::NewFrame();
	if (TrainerNavigation::ShouldToggleMenu(window))
	{
	    show = !show;
	    TrainerLog::Menu(show);
	}
	TrainerInputCapture::Update(show, window);

	ImGui::GetIO().MouseDrawCursor = show;
	if (show == true)
	{
		//InputHandler();
		//ImGui::GetIO().MouseDrawCursor = true;
		//ImGui::GetIO().WantCaptureMouse = true;
		ImGui::SetNextWindowSize(ImVec2(900, 850),ImGuiCond_FirstUseEver);  // sets default window size (width, height)

		const int appearanceStyleColorCount = fontManager.PushStyleColors();
		ImGuiStyle* style = &ImGui::GetStyle();
		style->WindowTitleAlign = ImVec2(0.5, 0.5);
		
		if (ImGui::Begin("Grand Theft Auto: Vice City - The Definitive Edition (ImGui Trainer)", NULL, ImGuiWindowFlags_NoCollapse))
		{
			fontManager.PushContentTextColor();

			const float scale = fontManager.GetScale();
			if (ImGui::BeginTabBar("MyTabBar"))
			{
				if (ImGui::BeginTabItem("Main"))
				{
					if (ImGui::Checkbox("Godmode", &Godmode_flag))
					{
						PlayToggleSound(Godmode_flag);
					}
					align_text("Numpad 0", ImGui::GetContentRegionAvail().x);
					
					uintptr_t health_ptr = mem::FindAddress(moduleBase + 0x4E2A628, { 0x4E4 });
					uintptr_t armor_ptr = mem::FindAddress(moduleBase + 0x4E2A628, { 0x4E8 });
					if (health_ptr && armor_ptr != NULL)
					{
						float health_value = *reinterpret_cast<float*>(health_ptr);
						float armor_value = *reinterpret_cast<float*>(armor_ptr);

						ImGui::SetNextItemWidth(80.0f * scale); // Set the width to 80 pixels
						if (ImGui::InputFloat("Health", &health_value, 0.0f, 0.0f, "%.0f", ImGuiInputTextFlags_EnterReturnsTrue))
						{
							// The value has changed; update the memory
							*reinterpret_cast<float*>(health_ptr) = health_value;

							PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
						}

						ImGui::SetNextItemWidth(80.0f * scale);
						if (ImGui::InputFloat("Armor", &armor_value, 0.0f, 0.0f, "%.0f", ImGuiInputTextFlags_EnterReturnsTrue))
						{
							// The value has changed; update the memory
							*reinterpret_cast<float*>(armor_ptr) = armor_value;

							PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
						}
					}

					if (ImGui::Checkbox("Super Damage/One Hit Kill", &ohk_flag))
					{
						PlayToggleSound(ohk_flag);
					}
					align_text("Numpad 1", ImGui::GetContentRegionAvail().x);

					uintptr_t stamina_ptr = mem::FindAddress(moduleBase + 0x4E2A628, { 0x8AC });
					if (ImGui::Checkbox("Infinite Stamina", &stamina_flag))
					{
						if (stamina_ptr)
						{
							staminaValue = *(float*)stamina_ptr;
						}

						PlayToggleSound(stamina_flag);
					}
					align_text("Numpad 2", ImGui::GetContentRegionAvail().x);
																									
					uintptr_t wanted_level_ptr = mem::FindAddress(moduleBase + 0x4E2A628, { 0x898, 0x20 });  // Wanted Level Stars
					uintptr_t chaos_meter_ptr = mem::FindAddress(moduleBase + 0x4E2A628, { 0x898, 0x0 });  // Chaos Meter
					if (ImGui::Checkbox("Wanted Level", &wanted_flag))
					{
						if (wanted_level_ptr && chaos_meter_ptr)
						{
							wantedLevel = *(DWORD*)wanted_level_ptr;
							chaosLevel = *(DWORD*)chaos_meter_ptr;
						}

						PlayToggleSound(wanted_flag);
					}

					if (wanted_level_ptr != NULL)
					{
						//int wantedLevel = *reinterpret_cast<int*>(wanted_level_ptr);

						ImGui::SameLine();
						ImGui::SetNextItemWidth(300.0f * scale); // Set the width to 300 pixels
						if (ImGui::SliderInt("##WantedLevel", (int*)(wanted_level_ptr), 0, 6))
						{
							Set_Wanted(*(int*)(wanted_level_ptr));

							PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
						}
						ImGui::SameLine();
						HelpMarker("Check the box to freeze Wanted Level. Note: If cops don't come after you (act aloof) at first, then attack them or do some sort of crime for it to take effect");
					}
					align_text("Numpad 3", ImGui::GetContentRegionAvail().x);
										
					if (ImGui::Checkbox("Freeze Mission Timer", &timer1_flag))
					{
						PlayToggleSound(timer1_flag);
					}
					align_text("Numpad 4", ImGui::GetContentRegionAvail().x);

					if (ImGui::Checkbox("Change Time of Day", &time_Flag))
					{
						PlayToggleSound(time_Flag);
					}
					ImGui::SameLine();
					HelpMarker("F6: Increase Time\nF7: Reverse Time\nDon't recommend going higher than 23 hours or lower than 0 hours.");
					if (time_Flag)
					{
						if (ImGui::Button("+", ImVec2(130.0f * scale, 50.0f * scale)))
						{
							increase_Time_Of_Day();

							PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
						}
						ImGui::SameLine();
						if (ImGui::Button("-", ImVec2(130.0f * scale, 50.0f * scale)))
						{
							decrease_Time_Of_Day();

							PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
						}
					}

					int* money_ptr = reinterpret_cast<int*>(moduleBase + 0x5247B80);
					if (money_ptr)
					{
						int step{ 10000 };
						ImGui::SetNextItemWidth(300.0f * scale); // Set the width to 300 pixels
						if (ImGui::InputScalar("Money", ImGuiDataType_S32, money_ptr, &step, nullptr, nullptr, ImGuiInputTextFlags_EnterReturnsTrue))
						{
							PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
						}
					}

					static const char* items3[] = { "Clear", "Overcast", "Rain/Lightning", 
						"Fog", "Hurricane" };
					static int selectedItem3 = 0; // Index of the selected item

					ImGui::Text("Change Weather  ");
					ImGui::SameLine();
					ImGui::SetNextItemWidth(270.0f * scale);
					if (ImGui::Combo("Select an option", &selectedItem3, items3, IM_ARRAYSIZE(items3)))
					{
						Change_Weather(selectedItem3);

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}

					ImGui::EndTabItem();
				}

				if (ImGui::BeginTabItem("Weapon"))
				{
					if (ImGui::Checkbox("Infinite Ammo & No Reload", &ammo_flag))
					{
						PlayToggleSound(ammo_flag);
					}
					ImGui::SameLine();
					HelpMarker("Make sure you have at least 1 ammo in your weapon when you use this");
					align_text("Numpad 5", ImGui::GetContentRegionAvail().x);

					static const char* items2[] = { "Brass Knuckles", "Screwdriver", "Golf Club", "Night Stick", "Knife",
						"Baseball Bat", "Hammer", "Meat Cleaver", "Machete", "Katana", "Chainsaw", "Grenade", "Remote Detonation Grenades",
						"Tear Gas", "Molotov Cocktails","Rocket", "Colt 45", "Python", "Shotgun", "Spas-12 Shotgun", "Stubby Shotgun",
						"Tec-9", "Uzi", "Ingram", "MP5", "M4", "Kruger", "Sniper Rifle", "Laser Scope Sniper Rifle",
						"Rocket Launcher", "Flame Thrower", "M60", "Minigun", "N/A", "N/A", "Camera" };
					static int selectedWeapon = 0; // Index of the selected item
					
					ImGui::SetNextItemWidth(450.0f * scale);
					if (ImGui::BeginCombo("Select an option", items2[selectedWeapon]))
					{
						bool is_selected = false;

						for (int i = 0; i < IM_ARRAYSIZE(items2); ++i)
						{
							is_selected = false;

							if (i == (int)selectedWeapon)
								is_selected = true;

							if (_stricmp(items2[i], "N/A"))
							{
								if (ImGui::Selectable(items2[i], is_selected))
								{
									selectedWeapon = i;
								}
							}

							if (is_selected)
								ImGui::SetItemDefaultFocus();
						}

						ImGui::EndCombo();
					}

					if (ImGui::Button("Give Weapon"))
					{
						weapontogive = (WEAPONS)weaponEnumMap[selectedWeapon];
						giveweapon_counter++;

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
					ImGui::NewLine();

					if (ImGui::Button("Give PROFESSIONALTOOLS set"))
					{
						giveweapon_counter2++;

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}

					if (ImGui::Button("Give NUTTERTOOLS set"))
					{
						giveweapon_counter3++;

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}

					if (ImGui::Button("Give THUGSTOOLS set"))
					{
						giveweapon_counter4++;

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}

					ImGui::EndTabItem();
				}

				if (ImGui::BeginTabItem("Fly/Teleport"))
				{
					if (ImGui::Checkbox("Player Speed", &pSpeed_Flag))
						PlayToggleSound(pSpeed_Flag);
					ImGui::SameLine();
					HelpMarker("Horizontal movement. Enable Player Fly separately to float and move vertically.\n\nKeyboard:\nhold Left Shift and control direction with mouse\nT - Speed up\nG - Slow down\n\nController:\nhold A and control direction with left stick");
					align_text("Numpad 6", ImGui::GetContentRegionAvail().x);
					if (ImGui::Checkbox("Player Fly", &pFly_Flag))
						PlayToggleSound(pFly_Flag);
					ImGui::SameLine();
					HelpMarker("Float and move vertically. Enable Player Speed separately for horizontal movement.\n\nKeyboard:\nSpace - Upwards\nCaps Lock - Downwards\nT - Speed up\nG - Slow down\n\nController:\nRB - Upwards\nD-pad down - Downwards");
					if (pSpeed_Flag || pFly_Flag)
					{
						ImGui::Text("Player Speed Modifier");
						ImGui::SameLine();
						ImGui::SetNextItemWidth(400.0f * scale);
						ImGui::SliderFloat("##PlayerSpeedSlider", &playerSpeed, 0.05f, 3.0f, "%.2f");
					}

					if (ImGui::Checkbox("Vehicle Speed", &vSpeed_Flag))
						PlayToggleSound(vSpeed_Flag);
					ImGui::SameLine();
					HelpMarker("Horizontal movement. Enable Vehicle Fly separately to float and move vertically.\n\nKeyboard:\nhold Left Shift and control direction with mouse\nT - Speed up\nG - Slow down\n\nController:\nhold A and control direction with left stick");
					align_text("Numpad 7", ImGui::GetContentRegionAvail().x);
					if (ImGui::Checkbox("Vehicle Fly", &vFly_Flag))
						PlayToggleSound(vFly_Flag);
					ImGui::SameLine();
					HelpMarker("Float and move vertically. Enable Vehicle Speed separately for horizontal movement.\n\nKeyboard:\nSpace - Upwards\nCaps Lock - Downwards\nT - Speed up\nG - Slow down\n\nController:\nhold A with RB to go upwards\nhold A with D-pad down to go downwards");
					if (vSpeed_Flag || vFly_Flag)
					{
						ImGui::Text("Vehicle Speed Modifier");
						ImGui::SameLine();
						ImGui::SetNextItemWidth(400.0f * scale);
						ImGui::SliderFloat("##VehicleSpeedSlider", &vehicleSpeed, 0.05f, 3.0f, "%.2f");
					}

					if (ImGui::Button("Save Location"))
					{
						SaveLocation();

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
					ImGui::SameLine();
					HelpMarker("Works for vehicle too");
					align_text("Ctrl+F2", ImGui::GetContentRegionAvail().x);

					if (ImGui::Button("Teleport to Saved Location"))
					{
						LoadLocation();

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
					ImGui::SameLine();
					HelpMarker("Works for vehicle too.\nNote: If you're going to use this with vehicle, then I suggest lifting your vehicle in air a bit (with Fly/No Clip) before doing so, otherwise your vehicle might flip upon teleport");
					align_text("Ctrl+F3", ImGui::GetContentRegionAvail().x);

					if (ImGui::Button("Undo Teleport"))
					{
						UndoLocation();

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
					ImGui::SameLine();
					HelpMarker("Works for vehicle too.\nNote: If you're going to use this with vehicle, then I suggest lifting your vehicle in air a bit (with Fly/No Clip) before doing so, otherwise your vehicle might flip upon teleport");
					align_text("Ctrl+F4", ImGui::GetContentRegionAvail().x);

					if (ImGui::Button("Teleport to Waypoint"))
					{
						WaypointTeleport();

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
					ImGui::SameLine();
					HelpMarker("Works for vehicle too.\nNote: If you're going to use this with vehicle, then I suggest lifting your vehicle in air a bit (with Fly/No Clip) before doing so, otherwise your vehicle might flip upon teleport");
					align_text("Ctrl+F5", ImGui::GetContentRegionAvail().x);

					ImGui::NewLine();
					if (ImGui::TreeNode("Coordinates"))
					{
						uintptr_t playerObj = Get_Player_Object();
						if (playerObj)
						{
							float* playerX_ptr = reinterpret_cast<float*>(playerObj + 0x38);
							float* playerY_ptr = reinterpret_cast<float*>(playerObj + 0x3C);
							float* playerZ_ptr = reinterpret_cast<float*>(playerObj + 0x40);
							ImGui::SetNextItemWidth(150.0f * scale);
							if (ImGui::InputFloat("Player X", playerX_ptr, 0.0f, 0.0f, "%.2f", ImGuiInputTextFlags_EnterReturnsTrue))
							{
								PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
							}
							ImGui::SetNextItemWidth(150.0f * scale);
							if (ImGui::InputFloat("Player Y", playerY_ptr, 0.0f, 0.0f, "%.2f", ImGuiInputTextFlags_EnterReturnsTrue))
							{
								PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
							}
							ImGui::SetNextItemWidth(150.0f * scale);
							if (ImGui::InputFloat("Player Z", playerZ_ptr, 0.0f, 0.0f, "%.2f", ImGuiInputTextFlags_EnterReturnsTrue))
							{
								PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
							}

							ImGui::Spacing();
							ImGui::Spacing();
							ImGui::Spacing();
							ImGui::Spacing();

							if (waypointBase)
							{
								float* waypointX_ptr = reinterpret_cast<float*>(waypointBase + 0x05244C8C);
								float* waypointY_ptr = reinterpret_cast<float*>(waypointBase + 0x05244C90);
								float* waypointZ_ptr = reinterpret_cast<float*>(waypointBase + 0x05244C94);
								ImGui::SetNextItemWidth(150.0f * scale);
								ImGui::InputFloat("Waypoint X", waypointX_ptr, 0.0f, 0.0f, "%.2f", ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_ReadOnly);
								ImGui::SetNextItemWidth(150.0f * scale);
								ImGui::InputFloat("Waypoint Y", waypointY_ptr, 0.0f, 0.0f, "%.2f", ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_ReadOnly);
								ImGui::SetNextItemWidth(150.0f * scale);
								ImGui::InputFloat("Waypoint Z", waypointZ_ptr, 0.0f, 0.0f, "%.2f", ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_ReadOnly);
							}
						}

						ImGui::TreePop();
					}

					ImGui::NewLine();

					if (ImGui::Button("Teleport to Hidden Package"))
					{
						Pickup_Teleport(HiddenPackage_Coords);

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}

					if (ImGui::Button("Teleport to Rampage"))
					{
						Pickup_Teleport(Rampage_Coords);

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
					ImGui::SameLine();
					ImGui::Text("  >  ");
					//ImGui::SameLine();
					//ImGui::Dummy(ImVec2(10.0f, 0.0f));
					ImGui::SameLine();
					if (ImGui::Button("Pass Rampage"))
					{
						uintptr_t rampage_ptr = mem::FindAddress(moduleBase + 0x4F71FDC, {});

						*(BYTE*)rampage_ptr = 0;

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}

					if (ImGui::Button("Teleport to Purchasable Safehouse"))
					{
						Pickup_Teleport(PSafehouse_Coords);

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}

					if (ImGui::Button("Teleport to Purchasable Asset"))
					{
						Pickup_Teleport(PAsset_Coords);

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
					ImGui::SameLine();
					HelpMarker("You will have to collect the current pickup in order to proceed to the next one. For example: without passing the current Rampage, you will not be able to teleport to the next one.");

					ImGui::EndTabItem();
				}
				
				if (ImGui::BeginTabItem("Vehicle"))
				{
					if (ImGui::Button("Repair Vehicle"))
					{
						Repair_Vehicle();

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
					ImGui::SameLine();
					HelpMarker("This will fix any cosmetic and functional damage to your current vehicle. It will not work if you've exited your vehicle. Press button or hotkey for it to restore Car/Bike tires as well");
					align_text("Numpad 8", ImGui::GetContentRegionAvail().x);
					
					uintptr_t vehicleHP_ptr = mem::FindAddress(moduleBase + 0x5247A80, { 0x320 });
					if (ImGui::Checkbox("Infinite Vehicle Health", &vehicleHP_flag))
					{
						if (vehicleHP_ptr)
						{
							vehicleHP = *(float*)vehicleHP_ptr;
						}

						PlayToggleSound(vehicleHP_flag);
					}
					ImGui::SameLine();
					ImGui::SetNextItemWidth(90.0f * scale);
					if (vehicleHP_ptr)
					{
						if (ImGui::InputFloat("##VehicleHP", (float*)vehicleHP_ptr, 0.0f, 0.0f, "%.0f", ImGuiInputTextFlags_EnterReturnsTrue))
						{
							vehicleHP = *(float*)vehicleHP_ptr;

							PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
						}
					}
					ImGui::SameLine();
					HelpMarker("This works for your current vehicle. It will not work if you've exited your vehicle. Check the box to freeze Vehicle Health and restore Car/Bike tires");
					align_text("Numpad 9", ImGui::GetContentRegionAvail().x);

					if (ImGui::Checkbox("Can't Fall Off Bike", &toggle10))
					{
						PlayToggleSound(toggle10);
					}
					
					static const char* items[] = { "Purple", "Green", "Yellow", "Gold", "Orange", "Salmon",
						"Cherry Red", "Red", "Blue", "Bright Blue", "Light Blue", "Navy", "Teal", "Grey", 
						"Black", "White" };
					static int selectedItem = 0; 

					ImGui::Text("Vehicle Color Changer  ");
					ImGui::SameLine();
					ImGui::SetNextItemWidth(230.0f * scale);
					if (ImGui::Combo("Select an option", &selectedItem, items, IM_ARRAYSIZE(items)))
					{
						selected_veh_color = selectedItem;
						veh_colorchange_counter++;

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}
					ImGui::SameLine();
					HelpMarker("Enter a vehicle then pick your color");

					if (ImGui::ColorEdit3("Primary Color Picker", (float*)&primary_color))
					{
						primary_material_counter++;
					}
					if (ImGui::ColorEdit3("Secondary Color Picker", (float*)&secondary_color))
					{
						secondary_material_counter++;
					}

					ImGui::NewLine();
					ImGui::PushID("MyCombo");
					static const char* items4[] = { "LANDSTALKER", "IDAHO", "STINGER", "LINERUNNER",
						"PERENNIAL", "SENTINEL", "RIO", "FIRETRUCK", "TRASHMASTER", "STRETCH",
						"MANANA", "INFERNUS", "VOODOO", "PONY", "MULE", "CHEETAH", "AMBULANCE",
						"FBI WASHINGTON", "MOONBEAM", "ESPERANTO", "TAXI", "WASHINGTON", "BOBCAT",
						"MR WHOOPEE", "BF INJECTION", "HUNTER", "POLICE", "ENFORCER", "SECURICAR",
						"BANSHEE", "PREDATOR", "BUS", "RHINO", "BARRACKS OL", "CUBAN HERMES",
						"HELICOPTER", "ANGEL", "COACH", "CABBIE", "STALLION", "RUMPO", "RC BANDIT",
						"ROMEROS HEARSE", "PACKER", "SENTINEL XS", "ADMIRAL", "SQUALO", "SEA SPARROW",
						"PIZZA BOY", "GANG BURRITO", "AIRTRAIN", "DODO", "SPEEDER", "REEFER", "TROPIC",
						"FLATBED", "YANKEE", "CADDY", "ZEBRA CAB", "TOP FUN", "SKIMMER", "PCJ 600",
						"FAGGIO", "FREEWAY", "RC BARON", "RC RAIDER", "GLENDALE", "OCEANIC", "SANCHEZ",
						"SPARROW", "PATRIOT", "LOVE FIST", "COAST GUARD", "DINGHY", "HERMES", "SABRE",
						"SABRE TURBO", "PHOENIX", "WALTON", "REGINA", "COMET", "DELUXO", "BURRITO",
						"SPAND EXPRESS", "MARQUIS", "BAGGAGE HANDLER", "KAUFMAN CAB", "MAVERICK",
						"VCN MAVERICK", "RANCHER", "FBI RANCHER", "VIRGO", "GREENWOOD", "CUBAN JETMAX",
						"HOTRING RACER", "SANDKING", "BLISTA COMPACT", "POLICE MAVERICK", "BOXVILLE",
						"BENSON", "MESA GRANDE", "RC GOBLIN", "HOTRING RACER 2", "HOTRING RACER 3",
						"BLOODRING BANGER", "BLOODRING BANGER 2", "POLICE CHEETAH" };
					static int selectedItem4 = 0;

					ImGui::Text("Vehicle Spawner  ");
										
					static ImGuiTextFilter filter;
										
					ImGui::SetNextItemWidth(350.0f * scale);
					if (ImGui::BeginCombo("Select an option", items4[selectedItem4]))
					{
						//ImGui::SameLine();
						ImGui::SetNextItemWidth(350.0f * scale);
						ImGui::InputText("Search Vehicle", filter.InputBuf, IM_ARRAYSIZE(filter.InputBuf));
						filter.Build();
						for (int n = 0; n < IM_ARRAYSIZE(items4); n++)
						{
							if (filter.PassFilter(items4[n]) || filter.InputBuf[0] == '\0')
							{
								bool is_selected = (selectedItem4 == n);
								if (ImGui::Selectable(items4[n], is_selected))
									selectedItem4 = n;
								if (is_selected)
									ImGui::SetItemDefaultFocus();
							}
						}
						ImGui::EndCombo();
					}

					ImGui::PopID();

					if (ImGui::Button("Spawn Vehicle"))
					{
						vehicletospawn = (VEHICLES)(selectedItem4 + 130);
						spawnvehicle_counter++;

						PlaySoundA(MAKEINTRESOURCEA(102), dll_handle, SND_RESOURCE | SND_ASYNC);
					}

					ImGui::EndTabItem();
				}

				/*if (ImGui::BeginTabItem("Credits"))
				{
					ImGui::Text("Trainer by Zenbeau & seifmagdi.\nSpecial thanks to seifmagdi for his continuous support.");
					ImGui::EndTabItem();
				}*/
				if (ImGui::BeginTabItem("Misc"))
				{
					fontManager.FontCombo(dll_handle);
					fontManager.ColorControls(dll_handle);
					ImGui::EndTabItem();
				}

				ImGui::EndTabBar();
			}
			ImGui::PopStyleColor();
			ImGui::PopStyleColor(appearanceStyleColorCount);
			ImGui::End();
		}
	}
	ImGui::EndFrame();
	ImGui::Render();

	ID3D11RenderTargetView* previousRenderTargets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
	ID3D11DepthStencilView* previousDepthStencil = nullptr;
	p_context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT,
		previousRenderTargets, &previousDepthStencil);
	p_context->OMSetRenderTargets(1, &mainRenderTargetView, nullptr);
	ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
	TrainerLog::Submitted(show,
		static_cast<int>(ImGui::GetDrawData()->DisplaySize.x), static_cast<int>(ImGui::GetDrawData()->DisplaySize.y),
		ImGui::GetDrawData()->TotalVtxCount, ImGui::GetDrawData()->TotalIdxCount);
	p_context->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT,
		previousRenderTargets, previousDepthStencil);
	for (ID3D11RenderTargetView* target : previousRenderTargets)
		if (target) target->Release();
	if (previousDepthStencil) previousDepthStencil->Release();
	// Never retain a startup buffer across Present or ResizeBuffers.
	mainRenderTargetView->Release();
	mainRenderTargetView = nullptr;

	const auto result = TRAINER_LOG_STATUS("Original Present", p_present(p_swap_chain, sync_interval, flags));
	if (Detach_ImGui.load() && flightCleanupComplete.load())
		Shutdown();
	return result;
}

void OrderStuff()
{
	if (Detach_ImGui)
	{
		ReleaseFlightGravity(playerFlightGravity);
		ResetControllerVehicleFlight();
		flightCleanupComplete.store(true);
		return;
	}
	static ULONGLONG lastFlightUpdate = 0;
	const ULONGLONG flightNow = GetTickCount64();
	if (flightNow - lastFlightUpdate >= 8)
	{
		lastFlightUpdate = flightNow;
		if (!pFly_Flag)
		{
			ReleaseFlightGravity(playerFlightGravity);
		}
		VehicleSpeed_Function();
		if (vFly_Flag) VehicleFly_Function();
		else ResetControllerVehicleFlight();
	}

	if (giveweapon_counter > 0)
	{
		Grant_Player_Weapon(weapontogive);  // give individual weapon
		giveweapon_counter--;
	}

	if (giveweapon_counter2 > 0)
	{
		PROFESSIONALTOOLS();
		giveweapon_counter2--;
	}

	if (giveweapon_counter3 > 0)
	{
		NUTTERTOOLS();
		giveweapon_counter3--;
	}

	if (giveweapon_counter4 > 0)
	{
		THUGSTOOLS();
		giveweapon_counter4--;
	}

	if (spawnvehicle_counter > 0)
	{
		Create_Vehicle(vehicletospawn);
		spawnvehicle_counter--;
	}

	if (veh_colorchange_counter > 0)
	{
		Change_VehicleColor(selected_veh_color);
		veh_colorchange_counter--;
	}

	uintptr_t vehicleBase = *reinterpret_cast<uintptr_t*>(moduleBase + 0x5247A80);

	if (primary_material_counter > 0)
	{
		if (vehicleBase)
		{
			uintptr_t material = *(uintptr_t*)(vehicleBase + 0x58);
			material = *(uintptr_t*)(material + 0x2D0);
			if (material)
			{
				material = *(uintptr_t*)(material + 0x0);
				if (material)
				{
					uintptr_t material_xF0 = *(uintptr_t*)(material + 0xF0);
					unsigned long value = *(unsigned long*)((uintptr_t)material_xF0);
					__declspec(align(32))
					unknownStruct unkstruct_ = {};
					unkstruct_.field1_ = value;
					Material_Color_Changer(material, unkstruct_, primary_color);
				}
			}
		}
		primary_material_counter--;
	}

	if (secondary_material_counter > 0)
	{
		if (vehicleBase)
		{
			uintptr_t material = *(uintptr_t*)(vehicleBase + 0x58);
			material = *(uintptr_t*)(material + 0x2D0 + 2 * 8);
			if (material)
			{
				material = *(uintptr_t*)(material + 0x0);
				if (material)
				{
					uintptr_t material_xF0 = *(uintptr_t*)(material + 0xF0);
					unsigned long value = *(unsigned long*)((uintptr_t)material_xF0);
					__declspec(align(32))
					unknownStruct unkstruct_ = {};
					unkstruct_.field1_ = value;
					Material_Color_Changer(material, unkstruct_, secondary_color);
				}
			}
		}
		secondary_material_counter--;
	}
}

HRESULT WINAPI detour_resizebuffers(IDXGISwapChain* swapchain, UINT BufferCount, UINT Width, UINT Height, DXGI_FORMAT NewFormat, UINT SwapChainFlags)
{
	// Render targets are released after each frame; do not cache a resized buffer.
	return TRAINER_LOG_STATUS("p_resizebuffers", p_resizebuffers(swapchain, BufferCount, Width, Height, NewFormat, SwapChainFlags));
}

DWORD __stdcall EjectThread(LPVOID lpParameter)
{
	Sleep(750);
	TrainerLog::Close();
    FreeLibraryAndExitThread(dll_handle, 0);
	return 0;
}

void Shutdown()
{
    TrainerLog::Write("Shutdown requested; restoring trainer hooks and rendering state.");
    TrainerLog::Flush();
	fontManager.SaveConfiguration();
	// Cleanup
	if (TRAINER_LOG_STATUS("MH_DisableHook", MH_DisableHook(MH_ALL_HOOKS)) != MH_OK) {
		return;
	}
	TrainerInputCapture::Shutdown();
	if (TRAINER_LOG_STATUS("MH_Uninitialize", MH_Uninitialize()) != MH_OK) {
		return;
	}
			
			// Restore bytes back when uninjecting cheat //

	// Godmode cheat hook
	uintptr_t module_address0 = moduleBase + 0x113B5A0;
	setmemory_back((void*)module_address0, (BYTE*)"\x40\x53\x55\x57\x41\x55\x41\x57\x48\x81\xEC\xB0\x00\x00\x00", 15);
													               
	// Super Damage / One Hit Kill cheat hook
	uintptr_t module_address1 = moduleBase + 0x113B5AF;
	setmemory_back((void*)module_address1, (BYTE*)"\x0F\xB6\x05\xE5\xBE\xF4\x03\x45\x32\xFF\x44\x0F\x29\x84\x24\x80\x00\x00\x00", 19);

	// Wanted (top of function) cheat hook
	uintptr_t module_address2 = moduleBase + 0x10DAF80;
	setmemory_back((void*)module_address2, (BYTE*)"\x48\x89\x5C\x24\x08\x57\x48\x83\xEC\x20\x8B\x01\x48\x8B\xD9", 15);

	// Free Mouse Cursor hook
	uintptr_t module_address3 = moduleBase + 0x1BE75E0;
	setmemory_back((void*)module_address3, (BYTE*)"\x48\x89\x5C\x24\x10\x48\x89\x74\x24\x18\x57\x48\x83\xEC\x20", 15);
	
	// Infinite Ammo cheat hook
	uintptr_t module_address4 = moduleBase + 0x11F88DD;
	setmemory_back((void*)module_address4, (BYTE*)"\x83\x7B\x08\x00\x7F\x43\x8B\x4B\x0C\x85\xC9\x0F\x8E\x75\x05\x00\x00", 17);

	// Freeze Mission Timer cheat hook
	uintptr_t module_address5 = moduleBase + 0x10A43D6;
	setmemory_back((void*)module_address5, (BYTE*)"\x43\x89\x8C\x20\xE0\x7A\x04\x05\x79\x1F\x47\x89\xBC\x20\xE0\x7A\x04\x05", 18);
						
	// Pickup Coords (Hidden packages, rampage, bribes etc.)
	uintptr_t module_address6 = moduleBase + 0x103F117;
	setmemory_back((void*)module_address6, (BYTE*)"\xF3\x0F\x10\x49\x04\xF3\x0F\x10\x01\xF3\x0F\x11\x40\x38", 14);

	// Automatic Vehicle Fly rotation hook
	uintptr_t module_address7 = moduleBase + 0x10B8CB0;
	setmemory_back((void*)module_address7, (BYTE*)"\x48\x83\xEC\x28\xF6\x81\xDB\x01\x00\x00\x01\x74\x14\x33\xC0", 15);

	// get Waypoints cheat hook
	uintptr_t module_address8 = moduleBase + 0x11F0889;
	setmemory_back((void*)module_address8, (BYTE*)"\xF3\x44\x0F\x10\x8C\x11\x8C\x4C\x24\x05\xF3\x44\x0F\x10\x84\x11\x90\x4C\x24\x05", 20);
													       
	// For calling functions from the Main Thread hook
	uintptr_t module_address9 = moduleBase + 0x10BCEA0;
	setmemory_back((void*)module_address9, (BYTE*)"\x48\x8B\xC4\x48\x89\x58\x08\x48\x89\x50\x10\x55\x56\x57", 14);

	// Can't Fall Off Bike hook
	uintptr_t module_address10 = moduleBase + 0x11BDC49;
	setmemory_back((void*)module_address10, (BYTE*)"\xC6\x44\x24\x28\x00\x4C\x8B\xCE\xBA\x27\x00\x00\x00\xC6\x44\x24\x20\x00", 18);
	
	ImGui_ImplDX11_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();

	if (mainRenderTargetView) { 
	mainRenderTargetView->Release(); 
	mainRenderTargetView = nullptr; }

	if (p_context) { 
	p_context->Release(); 
	p_context = nullptr; }

	if (p_device) {
	p_device->Release();
	p_device = nullptr; }

	TRAINER_LOG_WIN32("SetWindowLongPtr", SetWindowLongPtr(window, GWLP_WNDPROC, (LONG_PTR)(oWndProc)));
	CreateThread(0, 0, EjectThread, 0, 0, 0);
}

//"main" loop
int WINAPI main()
{
    TrainerLog::WorkerSession logSession(dll_handle, "DX11");
	/*while (*(HANDLE*)(moduleBase + 0x548AA50) == NULL)
	{
		Sleep(3000);
	}*/

	Sleep(3000);
		
	bool presentReady = false;
	for (int attempt = 0; attempt < 5 && !presentReady; ++attempt)
	{
		presentReady = TRAINER_LOG_BOOL("get_present_pointer", get_present_pointer());
		if (!presentReady) Sleep(1000);
	}
	if (!presentReady)
		return 1;

	MH_STATUS status = TRAINER_LOG_STATUS("MH_Initialize", MH_Initialize());
	if (status != MH_OK)
	{
		return 1;
	}

	if (TRAINER_LOG_STATUS("MH_CreateHook detour_present", MH_CreateHook(reinterpret_cast<void**>(p_present_target), &detour_present, reinterpret_cast<void**>(&p_present))) != MH_OK) {
		return 1;
	}

	if (TRAINER_LOG_STATUS("MH_CreateHook detour_resizebuffers", MH_CreateHook(reinterpret_cast<void**>(p_resizebuffers_target), &detour_resizebuffers, reinterpret_cast<void**>(&p_resizebuffers))) != MH_OK) {  // new
		return 1;
	}

	if (TRAINER_LOG_STATUS("MH_CreateHook FlightPlayerProcessControl",
		MH_CreateHook((void*)(moduleBase + 0x1150FF0), &FlightPlayerProcessControl,
			reinterpret_cast<void**>(&originalPlayerProcessControl))) != MH_OK)
		return 1;

	SetupGameHooks();
    TrainerLog::Write("Existing game hook setup completed.");
    TrainerLog::Flush();

	if (TRAINER_LOG_STATUS("MH_EnableHook", MH_EnableHook(MH_ALL_HOOKS)) != MH_OK) {
		return 1;
	}

	TrainerLog::Ready();

    while (!Detach_ImGui.load())
	{
        TrainerLog::Heartbeat();
		if (GetAsyncKeyState(VK_MENU) & 0x8000 && GetAsyncKeyState(VK_END) & 0x8000)
		{
			Detach_ImGui = true;
			break;
		}
		Sleep(10);
	}
	return 0;
}


BOOL __stdcall DllMain(HINSTANCE hModule, DWORD dwReason, LPVOID lpReserved)
{
	if (dwReason == DLL_PROCESS_ATTACH)
	{
		dll_handle = hModule;
		CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)main, NULL, 0, NULL);
	}
	else if (dwReason == DLL_PROCESS_DETACH)
	{

	}
	return TRUE;
}
