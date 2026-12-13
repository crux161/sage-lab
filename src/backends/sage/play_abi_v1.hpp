// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "scene_abi_v1.hpp"
#include <cstddef>
#include <cstdint>

// Frozen, editor-owned declarations for the SAGE ABI 1 play surface (S5:
// deterministic replay over a five-subsystem simulation, plus the physics
// calls play-in-editor needs). No SDK headers are included. sage_play.cpp
// compares each declaration below with the installed SDK's own header text
// before resolving any entry point, and refuses a mismatch.
namespace lab::sage_v1::play {
using scene::Allocator;
using scene::Entity;
using scene::Guid;
using scene::Result;
using scene::World;
struct PhysicsWorld;
constexpr uint32_t KeyCount = 62, MouseButtonCount = 3, GamepadButtonCount = 12, GamepadAxisCount = 6;
struct Input {
    uint8_t keyDown[KeyCount], keyPressed[KeyCount], keyReleased[KeyCount];
    uint8_t mouseDown[MouseButtonCount], mousePressed[MouseButtonCount], mouseReleased[MouseButtonCount];
    float mouseX, mouseY, mouseDx, mouseDy;
    uint8_t gamepadConnected;
    uint8_t gamepadDown[GamepadButtonCount], gamepadPressed[GamepadButtonCount], gamepadReleased[GamepadButtonCount];
    float gamepadAxes[GamepadAxisCount];
};
struct ReplayOps {
    Result (*snapshot)(void* user, const Allocator*, uint8_t** outBytes, size_t* outSize);
    Result (*restore)(void* user, const uint8_t* bytes, size_t size);
    Result (*step)(void* user, const Input*);
    void* user;
};
struct ReplayLog;
struct SimState {
    World* world;          // required
    PhysicsWorld* physics; // optional
    void* script;          // SageScriptVm*, optionally owned by the play session
    void* sequencer;       // SageSequencer*, unused by the editor
    void* sky;             // SageSky*, unused by the editor
    Input currentInput;
};
struct PhysicsConfig { float gravity[3]; uint32_t solverIterations; };

static_assert(offsetof(Input, mouseX) == 196 && offsetof(Input, gamepadConnected) == 212 && offsetof(Input, gamepadAxes) == 252, "SAGE ABI 1 layout");
static_assert(sizeof(Input) == 276 && sizeof(ReplayOps) == 32 && sizeof(PhysicsConfig) == 16, "SAGE ABI 1 layout");
static_assert(offsetof(SimState, currentInput) == 40 && sizeof(SimState) == 320, "SAGE ABI 1 layout");

// Normalized (comment- and whitespace-free) declarations from SAGE 0.14 S5 headers.
// The enums pin the array lengths that size SageInput.
using scene::Declaration;
inline constexpr Declaration declarations[] = {
    {"sage_platform.h", "typedef enum SageKey {", "} SageKey;",
     "typedefenumSageKey{SAGE_KEY_UNKNOWN=0,SAGE_KEY_A,SAGE_KEY_B,SAGE_KEY_C,SAGE_KEY_D,SAGE_KEY_E,SAGE_KEY_F,SAGE_KEY_G,SAGE_KEY_H,"
     "SAGE_KEY_I,SAGE_KEY_J,SAGE_KEY_K,SAGE_KEY_L,SAGE_KEY_M,SAGE_KEY_N,SAGE_KEY_O,SAGE_KEY_P,SAGE_KEY_Q,SAGE_KEY_R,SAGE_KEY_S,"
     "SAGE_KEY_T,SAGE_KEY_U,SAGE_KEY_V,SAGE_KEY_W,SAGE_KEY_X,SAGE_KEY_Y,SAGE_KEY_Z,SAGE_KEY_0,SAGE_KEY_1,SAGE_KEY_2,SAGE_KEY_3,"
     "SAGE_KEY_4,SAGE_KEY_5,SAGE_KEY_6,SAGE_KEY_7,SAGE_KEY_8,SAGE_KEY_9,SAGE_KEY_UP,SAGE_KEY_DOWN,SAGE_KEY_LEFT,SAGE_KEY_RIGHT,"
     "SAGE_KEY_SPACE,SAGE_KEY_RETURN,SAGE_KEY_ESCAPE,SAGE_KEY_TAB,SAGE_KEY_BACKSPACE,SAGE_KEY_LSHIFT,SAGE_KEY_RSHIFT,SAGE_KEY_LCTRL,"
     "SAGE_KEY_RCTRL,SAGE_KEY_F1,SAGE_KEY_F2,SAGE_KEY_F3,SAGE_KEY_F4,SAGE_KEY_F5,SAGE_KEY_F6,SAGE_KEY_F7,SAGE_KEY_F8,SAGE_KEY_F9,"
     "SAGE_KEY_F10,SAGE_KEY_F11,SAGE_KEY_F12,SAGE_KEY_COUNT}SageKey;"},
    {"sage_platform.h", "typedef enum SageMouseButton {", "} SageMouseButton;",
     "typedefenumSageMouseButton{SAGE_MOUSE_LEFT=0,SAGE_MOUSE_MIDDLE=1,SAGE_MOUSE_RIGHT=2,SAGE_MOUSE_BUTTON_COUNT=3}SageMouseButton;"},
    {"sage_platform.h", "typedef enum SageGamepadButton {", "} SageGamepadButton;",
     "typedefenumSageGamepadButton{SAGE_GAMEPAD_SOUTH=0,SAGE_GAMEPAD_EAST,SAGE_GAMEPAD_WEST,SAGE_GAMEPAD_NORTH,SAGE_GAMEPAD_DPAD_UP,"
     "SAGE_GAMEPAD_DPAD_DOWN,SAGE_GAMEPAD_DPAD_LEFT,SAGE_GAMEPAD_DPAD_RIGHT,SAGE_GAMEPAD_LSHOULDER,SAGE_GAMEPAD_RSHOULDER,"
     "SAGE_GAMEPAD_START,SAGE_GAMEPAD_BACK,SAGE_GAMEPAD_BUTTON_COUNT}SageGamepadButton;"},
    {"sage_platform.h", "typedef enum SageGamepadAxis {", "} SageGamepadAxis;",
     "typedefenumSageGamepadAxis{SAGE_GAMEPAD_AXIS_LEFT_X=0,SAGE_GAMEPAD_AXIS_LEFT_Y,SAGE_GAMEPAD_AXIS_RIGHT_X,SAGE_GAMEPAD_AXIS_RIGHT_Y,"
     "SAGE_GAMEPAD_AXIS_TRIGGER_LEFT,SAGE_GAMEPAD_AXIS_TRIGGER_RIGHT,SAGE_GAMEPAD_AXIS_COUNT}SageGamepadAxis;"},
    {"sage_platform.h", "typedef struct SageInput {", "} SageInput;",
     "typedefstructSageInput{uint8_tkey_down[SAGE_KEY_COUNT];uint8_tkey_pressed[SAGE_KEY_COUNT];uint8_tkey_released[SAGE_KEY_COUNT];"
     "uint8_tmouse_down[SAGE_MOUSE_BUTTON_COUNT];uint8_tmouse_pressed[SAGE_MOUSE_BUTTON_COUNT];uint8_tmouse_released[SAGE_MOUSE_BUTTON_COUNT];"
     "floatmouse_x;floatmouse_y;floatmouse_dx;floatmouse_dy;uint8_tgamepad_connected;uint8_tgamepad_down[SAGE_GAMEPAD_BUTTON_COUNT];"
     "uint8_tgamepad_pressed[SAGE_GAMEPAD_BUTTON_COUNT];uint8_tgamepad_released[SAGE_GAMEPAD_BUTTON_COUNT];"
     "floatgamepad_axes[SAGE_GAMEPAD_AXIS_COUNT];}SageInput;"},
    {"sage_replay.h", "typedef struct SageReplayOps {", "} SageReplayOps;",
     "typedefstructSageReplayOps{SageResult(*snapshot)(void*user,constSageAllocator*allocator,uint8_t**out_bytes,size_t*out_size);"
     "SageResult(*restore)(void*user,constuint8_t*bytes,size_tsize);SageResult(*step)(void*user,constSageInput*input);void*user;}SageReplayOps;"},
    {"sage_replay.h", "typedef struct SageSimState {", "} SageSimState;",
     "typedefstructSageSimState{SageWorld*world;SagePhysicsWorld*physics;SageScriptVm*script;SageSequencer*seq;SageSky*sky;"
     "SageInputcurrent_input;}SageSimState;"},
    {"sage_replay.h", "SageReplayLog* sage_replay_log_create(", ";",
     "SageReplayLog*sage_replay_log_create(constSageReplayOps*ops,uint32_tkeyframe_interval,uint32_tcapacity_ticks,constSageAllocator*allocator);"},
    {"sage_replay.h", "void sage_replay_log_destroy(", ";", "voidsage_replay_log_destroy(SageReplayLog*log);"},
    {"sage_replay.h", "SageResult sage_replay_log_record(", ";",
     "SageResultsage_replay_log_record(SageReplayLog*log,uint64_ttick,constSageInput*input);"},
    {"sage_replay.h", "SageResult sage_replay_log_scrub(", ";", "SageResultsage_replay_log_scrub(SageReplayLog*log,uint64_ttarget_tick);"},
    {"sage_replay.h", "uint64_t sage_replay_log_first_tick(", ";", "uint64_tsage_replay_log_first_tick(constSageReplayLog*log);"},
    {"sage_replay.h", "uint64_t sage_replay_log_last_tick(", ";", "uint64_tsage_replay_log_last_tick(constSageReplayLog*log);"},
    {"sage_replay.h", "SageResult sage_sim_snapshot(", ";",
     "SageResultsage_sim_snapshot(constSageSimState*sim,constSageAllocator*allocator,uint8_t**out_bytes,size_t*out_size);"},
    {"sage_replay.h", "SageReplayOps sage_replay_ops_sim(", ";", "SageReplayOpssage_replay_ops_sim(SageSimState*sim);"},
    {"sage_phys.h", "typedef struct SagePhysicsConfig {", "} SagePhysicsConfig;",
     "typedefstructSagePhysicsConfig{floatgravity_mps2[3];uint32_tsolver_iterations;}SagePhysicsConfig;"},
    {"sage_phys.h", "const char* sage_phys_backend_name(", ";", "constchar*sage_phys_backend_name(void);"},
    {"sage_phys.h", "SagePhysicsConfig sage_phys_config_default(", ";", "SagePhysicsConfigsage_phys_config_default(void);"},
    {"sage_phys.h", "SagePhysicsWorld* sage_phys_world_create(", ";", "SagePhysicsWorld*sage_phys_world_create(constSagePhysicsConfig*config);"},
    {"sage_phys.h", "SageResult sage_phys_world_bind(", ";", "SageResultsage_phys_world_bind(SagePhysicsWorld*physics,SageWorld*world);"},
    {"sage_phys.h", "SageResult sage_phys_world_destroy(", ";", "SageResultsage_phys_world_destroy(SagePhysicsWorld*physics);"},
    {"sage_phys.h", "int32_t sage_phys_body_is_sleeping(", ";",
     "int32_tsage_phys_body_is_sleeping(constSagePhysicsWorld*physics,SageEntityentity);"},
    {"sage_phys.h", "uint64_t sage_phys_world_pose_hash64(", ";", "uint64_tsage_phys_world_pose_hash64(constSagePhysicsWorld*physics);"},
    {"sage_phys.h", "SageResult sage_phys_body_get_velocity(", ";",
     "SageResultsage_phys_body_get_velocity(constSagePhysicsWorld*physics,SageEntityentity,floatout_linear_velocity_mps[3],"
     "floatout_angular_velocity_rps[3]);"},
    {"sage_phys.h", "SageResult sage_phys_body_apply_impulse(", ";",
     "SageResultsage_phys_body_apply_impulse(SagePhysicsWorld*physics,SageEntityentity,constfloatimpulse_ns[3]);"},
    {"sage_ecs.h", "SageEntity sage_ecs_entity_find_by_guid(", ";", "SageEntitysage_ecs_entity_find_by_guid(constSageWorld*world,SageGuidguid);"},
    {"sage_ecs.h", "float sage_ecs_fixed_step(", ";", "floatsage_ecs_fixed_step(constSageWorld*world);"},
    {"sage_ecs.h", "uint64_t sage_ecs_simulation_tick(", ";", "uint64_tsage_ecs_simulation_tick(constSageWorld*world);"},
    {"sage_ecs.h", "SageWorldConfig sage_ecs_config_default(", ";", "SageWorldConfigsage_ecs_config_default(void);"},
    {"sage_ecs.h", "SageWorld* sage_ecs_world_create(", ";", "SageWorld*sage_ecs_world_create(constSageWorldConfig*config);"},
    {"sage_ecs.h", "void sage_ecs_world_destroy(", ";", "voidsage_ecs_world_destroy(SageWorld*world);"},
};
}
