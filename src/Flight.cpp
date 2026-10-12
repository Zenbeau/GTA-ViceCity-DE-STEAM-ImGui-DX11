#define WIN32_LEAN_AND_MEAN
#include "globals.h"
#include "Flight.h"
#include "TrainerLog.h"
#include "../ext/MinHook/MinHook.h"
#include <cmath>

bool pSpeed_Flag = false;
bool pFly_Flag = false;
float playerSpeed{ 0.55f };
bool vSpeed_Flag = false;
bool vFly_Flag = false;
bool controllerVehicleFlyActive = false;
float vehicleSpeed{ 0.60f };


static FlyControllerInput GetFlyControllerInput()
{
	FlyControllerInput input;
	if (show || GetForegroundWindow() != window)
		return input;

	XINPUT_STATE state{};
	if (!TrainerInputCapture::ReadFlightControllerState(state))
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

FlightGravityState playerFlightGravity, vehicleFlightGravity;
std::atomic<bool> flightCleanupComplete{ false };

// Serialize flight state inspection with the two game-thread callbacks.
static SRWLOCK flightStateLock = SRWLOCK_INIT;
static std::atomic<DWORD> flightGameThreadId{ 0 };
struct FlightStateScope
{
    FlightStateScope() { AcquireSRWLockExclusive(&flightStateLock); }
    ~FlightStateScope() { ReleaseSRWLockExclusive(&flightStateLock); }
};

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

// Trainer input bypasses game capture, so gate movement keys explicitly.
static bool FlightKeyDown(int key)
{
    return !show && GetForegroundWindow() == window &&
        (GetAsyncKeyState(key) & 0x8000) != 0;
}

static float GetFlightSpeed(float speed)
{
	if (FlightKeyDown('T')) speed *= 2.0f;
	else if (FlightKeyDown('G')) speed *= 0.5f;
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
uintptr_t playerFlightMovementEntity = 0;
bool playerFlightMovementApplied = false;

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

static void PlayerFly_Function()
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
	const bool keyboardForward = FlightKeyDown(VK_LSHIFT);
	const float x = controller.move ? controller.stickX : 0.0f;
	const float y = (keyboardForward ? 1.0f : 0.0f) + (controller.move ? controller.stickY : 0.0f);
	const float directionX = forwardX * y + forwardY * x;
	const float directionY = forwardY * y - forwardX * x;
	const bool moving = pSpeed_Flag && (directionX != 0.0f || directionY != 0.0f);
	const bool up = pFly_Flag && ((FlightKeyDown(VK_SPACE)) || controller.ascend);
	const bool down = pFly_Flag && ((FlightKeyDown(VK_CAPITAL)) || controller.descend);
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

PlayerProcessControl originalPlayerProcessControl = nullptr;

static void __fastcall FlightPlayerProcessControl(uintptr_t entity)
{
	originalPlayerProcessControl(entity);
	FlightStateScope scope;
	// Native control updates standing/tasks first. Set flight velocity afterwards,
	// before world collision, including when a stationary ped skips collision.
	if (!Detach_ImGui.load() && (pFly_Flag || pSpeed_Flag || playerFlightMovementApplied) &&
		entity == Get_Player_Object2())
		PlayerFly_Function();
}


ControllerVehicleFlightState controllerVehicleFlight;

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

uintptr_t vehicleSpeedMovementEntity = 0;
bool vehicleSpeedMovementApplied = false;

static void SmoothVehicleStickSteering(uintptr_t matrix, float& x, float& y, float elapsedMs)
{
	constexpr float vehicleTurnResponse = 0.5f; // 50% less angular correction per 8 ms update.
	const float magnitude = std::sqrt(x * x + y * y);
	const float currentX = *(float*)(matrix + 0x10);
	const float currentY = *(float*)(matrix + 0x14);
	if (!std::isfinite(magnitude) || magnitude < 0.0001f ||
		!std::isfinite(currentX) || !std::isfinite(currentY) ||
		currentX * currentX + currentY * currentY < 0.0001f) return;
	const float current = std::atan2(currentY, currentX);
	const float target = std::atan2(y, x);
	const float delta = std::atan2(std::sin(target - current), std::cos(target - current));
	// Scale elapsed time so turn response stays consistent at different frame rates.
	const float response = 1.0f - std::pow(1.0f - vehicleTurnResponse, elapsedMs / 8.0f);
	const float heading = current + delta * response;
	x = std::cos(heading) * magnitude;
	y = std::sin(heading) * magnitude;
}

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
	const bool keyboardForward = FlightKeyDown(VK_LSHIFT);
	const float x = controller.move ? controller.stickX : 0.0f;
	const float y = (keyboardForward ? 1.0f : 0.0f) + (controller.move ? controller.stickY : 0.0f);
	static ULONGLONG lastSteeringUpdate = 0;
	static uintptr_t lastSteeringVehicle = 0;
	const ULONGLONG steeringNow = GetTickCount64();
	const float elapsedMs = (lastSteeringVehicle == vehicle && vehicleSpeedMovementApplied && lastSteeringUpdate)
		? static_cast<float>(steeringNow - lastSteeringUpdate) : 8.0f;
	lastSteeringUpdate = steeringNow;
	lastSteeringVehicle = vehicle;
	const bool moving = vSpeed_Flag && (x != 0.0f || y != 0.0f);
	if (moving)
	{
		float forwardX, forwardY;
		GetFlightCameraHeading(forwardX, forwardY);
		float directionX = forwardX * y + forwardY * x;
		float directionY = forwardY * y - forwardX * x;
		if (controller.move && (controller.stickX != 0.0f || controller.stickY != 0.0f))
			SmoothVehicleStickSteering(matrix, directionX, directionY, elapsedMs);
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

static void VehicleFly_Function()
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
	const bool up = (FlightKeyDown(VK_SPACE)) || (controller.move && controller.ascend);
	const bool down = (FlightKeyDown(VK_CAPITAL)) || (controller.move && controller.descend);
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

bool Flight::CreatePlayerControlHook()
{
	return TRAINER_LOG_STATUS("MH_CreateHook FlightPlayerProcessControl",
		MH_CreateHook((void*)(moduleBase + 0x1150FF0), &FlightPlayerProcessControl,
			reinterpret_cast<void**>(&originalPlayerProcessControl))) == MH_OK;
}

static void DeactivateFlightState()
{
	pSpeed_Flag = pFly_Flag = vSpeed_Flag = vFly_Flag = false;
	const uintptr_t player = Get_Player_Object2();
	if (player && playerFlightMovementApplied && playerFlightMovementEntity == player)
		SetFlightHorizontalVelocity(player, 0.0f, 0.0f, 0.0f);
	const uintptr_t vehicle = GetOccupiedPlayerVehicle();
	if (vehicle && vehicleSpeedMovementApplied && vehicleSpeedMovementEntity == vehicle)
		SetFlightHorizontalVelocity(vehicle, 0.0f, 0.0f, 0.0f);
	playerFlightMovementEntity = vehicleSpeedMovementEntity = 0;
	playerFlightMovementApplied = vehicleSpeedMovementApplied = false;
	ReleaseFlightGravity(playerFlightGravity);
	ResetControllerVehicleFlight();
}

void Flight::DeactivateOnGameThread()
{
    FlightStateScope scope;
    DeactivateFlightState();
}

bool Flight::FinishCleanupIfIdle()
{
    if (flightCleanupComplete.load()) return true;
    if (!Detach_ImGui.load() || !TryAcquireSRWLockExclusive(&flightStateLock)) return false;
    // Without applied movement or registered gravity references, there is no
    // engine work to wait for. This also permits unload from a paused menu.
    const bool idle = !playerFlightGravity.entity && !vehicleFlightGravity.entity &&
        !playerFlightMovementApplied && !vehicleSpeedMovementApplied;
    if (idle)
    {
        pSpeed_Flag = pFly_Flag = vSpeed_Flag = vFly_Flag = false;
        controllerVehicleFlyActive = false;
        flightCleanupComplete.store(true);
    }
    ReleaseSRWLockExclusive(&flightStateLock);
    return idle;
}

bool Flight::UpdateOnGameThread()
{
    flightGameThreadId.store(GetCurrentThreadId());
    FlightStateScope scope;
	if (Detach_ImGui)
	{
		if (!flightCleanupComplete.load()) DeactivateFlightState();
		flightCleanupComplete.store(true);
		return false;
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
	return true;
}

// Unreal continues pumping its game window while simulation is paused.
// Execute native reference cleanup only on the previously observed game thread.
static UINT FlightCleanupMessage()
{
    static const UINT message = RegisterWindowMessageW(L"Zenbeau.GTA.FlightCleanup");
    return message;
}

void Flight::RequestCleanup(HWND gameWindow)
{
    static ULONGLONG nextRequest = 0;
    const ULONGLONG now = GetTickCount64();
    if (now < nextRequest) return;
    nextRequest = now + 1000;
    const UINT message = FlightCleanupMessage();
    if (message && gameWindow) PostMessageW(gameWindow, message, 0, 0);
}

bool Flight::HandleCleanupMessage(UINT message)
{
    const UINT cleanupMessage = FlightCleanupMessage();
    if (!cleanupMessage || message != cleanupMessage) return false;
    if (Detach_ImGui.load() && GetCurrentThreadId() == flightGameThreadId.load())
    {
        FlightStateScope scope;
        if (!flightCleanupComplete.load()) DeactivateFlightState();
        flightCleanupComplete.store(true);
    }
    return true;
}
