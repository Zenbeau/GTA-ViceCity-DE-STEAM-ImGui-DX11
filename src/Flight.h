#pragma once
#include <cstdint>
#include <atomic>
#include <Windows.h>
#include <xinput.h>

extern "C"
{
    // Speed/Fly controls share one modifier per entity type.
    extern bool pSpeed_Flag;
    extern bool pFly_Flag;
    extern float playerSpeed;
    extern bool vSpeed_Flag;
    extern bool vFly_Flag;
    extern bool controllerVehicleFlyActive;
    extern float vehicleSpeed;

    // Assembly rotation hook interface.
    extern uintptr_t JumpBack7;
    extern uintptr_t conditionaljumpD;
    void VehicleFlyRotation();
}

struct FlyControllerInput
{
	float stickX = 0.0f;
	float stickY = 0.0f;
	bool move = false;
	bool connected = false;
	bool ascend = false;
	bool descend = false;
};

// Flight state: declarations here, a single definition in Flight.cpp.
struct FlightGravityState
{
	uintptr_t entity = 0; // Registered engine reference: cleared on destruction.
	bool originallyEnabled = false;
};

struct ControllerVehicleFlightState
{
	uintptr_t vehicle = 0;
	bool hovering = false;
	bool landed = false;
	bool descending = false;
	float lastZ = 0.0f;
	ULONGLONG descentBlockedSince = 0;
};

using PlayerProcessControl = void(__fastcall*)(uintptr_t);

extern FlightGravityState playerFlightGravity, vehicleFlightGravity;
extern std::atomic<bool> flightCleanupComplete;
extern uintptr_t playerFlightMovementEntity;
extern bool playerFlightMovementApplied;
extern PlayerProcessControl originalPlayerProcessControl;
extern ControllerVehicleFlightState controllerVehicleFlight;
extern uintptr_t vehicleSpeedMovementEntity;
extern bool vehicleSpeedMovementApplied;

// Main.cpp owns the existing input-capture hooks and controller state.
namespace TrainerInputCapture
{
    bool ReadFlightControllerState(XINPUT_STATE& state);
}

namespace Flight
{
    bool CreatePlayerControlHook();
    // Clear movement and restore native gravity/references on the game thread.
    void DeactivateOnGameThread();
    // Returns false after game-thread cleanup when detach is requested.
    bool UpdateOnGameThread();
    // May finish from Present only if no engine state needs restoring.
    bool FinishCleanupIfIdle();
    void RequestCleanup(HWND gameWindow);
    bool HandleCleanupMessage(UINT message);
}
