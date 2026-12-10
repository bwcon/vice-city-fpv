// GTA VI native hashes used by the mod (build 1.0.2.1), from the named table
// built into ViceHook 0.3.2; the same hashes as Noclip FPV Drone's layout
// table where both have one. 0 = not found yet: shv::call refuses it.
#pragma once
#include <cstdint>

namespace nat {

constexpr uint64_t PLAYER_ID = 0;  // not in ViceHook's table yet
constexpr uint64_t PLAYER_PED_ID = 0x6471F11FF69D8A77;  // VI args - ret e (verified-medium)
constexpr uint64_t SET_PLAYER_CONTROL = 0;  // (player, bool, int flags)  not in ViceHook's table yet

constexpr uint64_t GET_ENTITY_COORDS = 0x6C660BB25792A0F9;   // (entity, bool alive) -> Vector3
constexpr uint64_t GET_ENTITY_HEADING = 0x91D0AAF83DCF226A;  // (entity) -> float
constexpr uint64_t GET_ENTITY_TYPE = 0x5B994B1F68096953;     // 0 none, 1 ped, 2 vehicle, 3 object
constexpr uint64_t IS_ENTITY_DEAD = 0x18AFB44582A4E077;      // (entity, bool)
constexpr uint64_t FREEZE_ENTITY_POSITION = 0x294E68AB82610485;  // VI args eb ret - (corroborated)
constexpr uint64_t SET_ENTITY_INVINCIBLE = 0x3BD903475A3C78C9;  // (entity, bool, bool)
constexpr uint64_t SET_ENTITY_COORDS = 0xF9F5FD94F97BC258;  // (entity, x, y, z, bool, bool, bool, bool clearArea)
constexpr uint64_t SET_ENTITY_HEADING = 0xBA3B9AE430D463F9;  // VI args ef ret - (corroborated)

constexpr uint64_t GET_HASH_KEY = 0x36D40BF6D8EA1B16;  // (const char *) -> Hash
constexpr uint64_t IS_MODEL_IN_CDIMAGE = 0x8E930071290C4928;  // VI args h ret b (corroborated)
constexpr uint64_t REQUEST_MODEL = 0x9DB903CF05D701C5;  // VI args hb ret - (corroborated)
constexpr uint64_t HAS_MODEL_LOADED = 0x622A2E49ED7C4747;  // VI args h ret b (corroborated)
constexpr uint64_t SET_MODEL_AS_NO_LONGER_NEEDED = 0xD742B065B5269106;  // VI args h ret - (corroborated)
// (model, x, y, z, isNetwork, bScriptHostObj, dynamic, p7) -> Object
constexpr uint64_t CREATE_OBJECT_NO_OFFSET = 0;  // not in ViceHook's table yet
constexpr uint64_t DELETE_ENTITY = 0x42E65B68B32C7387;  // (Entity *)
constexpr uint64_t IS_MODEL_A_VEHICLE = 0xD21824F5CAB09D98;  // VI args h ret b (corroborated)
constexpr uint64_t GET_MODEL_DIMENSIONS = 0x2FAB58182347222A;  // (model, Vector3 *min, Vector3 *max)
// (model, x, y, z, heading, isNetwork, bScriptHostVeh, p7) -> Vehicle
constexpr uint64_t CREATE_VEHICLE = 0;  // not in ViceHook's table yet
constexpr uint64_t SET_VEHICLE_ENGINE_ON = 0x3465D18749B305EB;  // (vehicle, on, instantly, disableAutoStart)
constexpr uint64_t DOES_ENTITY_EXIST = 0xD1F0E9882BD42914;  // VI args e ret b (corroborated)
constexpr uint64_t SET_ENTITY_AS_MISSION_ENTITY = 0xF7D1A79123E63D77;  // (entity, bool, bool)
constexpr uint64_t SET_ENTITY_COLLISION = 0xF6BAC47309907DF6;          // (entity, toggle, keepPhysics)
constexpr uint64_t SET_ENTITY_COORDS_NO_OFFSET = 0x53E25C7ADC65CCAE;   // (entity, x, y, z, bool, bool, bool)
constexpr uint64_t SET_ENTITY_QUATERNION = 0;         // (entity, x, y, z, w)  not in ViceHook's table yet
constexpr uint64_t SET_ENTITY_VISIBLE = 0x37B27ED0E86B4B03;            // (entity, toggle, bool)
constexpr uint64_t SET_ENTITY_ALPHA = 0xE2618458F20896D4;              // (entity, alpha 0-255, skin)
constexpr uint64_t GET_ENTITY_MODEL = 0x6DEF2C9A2589560C;              // (entity) -> model hash

constexpr uint64_t CREATE_CAM = 0;  // (name, bool)  not in ViceHook's table yet
constexpr uint64_t SET_CAM_ACTIVE = 0x9EC7FF3778D6A435;  // VI args ib ret - (corroborated)
constexpr uint64_t RENDER_SCRIPT_CAMS = 0x1B6BD1B0CCD7EE98;  // (render, ease, easeTime, p3, p4, p5)
constexpr uint64_t SET_CAM_COORD = 0x611B6219061182BE;  // VI args ivb ret - (corroborated)
constexpr uint64_t SET_CAM_ROT = 0xF52878E69C20597E;  // (cam, pitch, roll, yaw, rotationOrder)
constexpr uint64_t SET_CAM_FOV = 0x77262BD6D89991A6;  // VI args if ret - (corroborated)
constexpr uint64_t SET_CAM_NEAR_CLIP = 0x8D59EC9B56DBFD7D;  // VI args if ret - (corroborated)
constexpr uint64_t DESTROY_CAM = 0x2802AEBAB1981F49;  // (cam, bool)
constexpr uint64_t SET_GAMEPLAY_CAM_RELATIVE_HEADING = 0;  // not in ViceHook's table yet

constexpr uint64_t SET_FOCUS_POS_AND_VEL = 0x99BABF1DDA091077;  // streaming focus (x, y, z, vx, vy, vz)
constexpr uint64_t REQUEST_COLLISION_AT_COORD = 0x9D5FCC36F5C8DF0E;  // (x, y, z)

// Ped bones and props (the pilot's goggles).
constexpr uint64_t GET_PED_BONE_INDEX = 0x41A551CEC0BD72F7;  // (ped, bone id) -> index
// (entity, target, bone, x, y, z, rx, ry, rz, p9, softPinning, collision, isPed, rotOrder, syncRot, p15)
constexpr uint64_t ATTACH_ENTITY_TO_ENTITY = 0x54F86920946442C7;  // VI args eeivvbbbbi ret - (corroborated)
constexpr uint64_t GET_PED_PROP_INDEX = 0;          // (ped, slot, p2) -> drawable, -1 none  not in ViceHook's table yet
constexpr uint64_t GET_PED_PROP_TEXTURE_INDEX = 0;  // (ped, slot)  not in ViceHook's table yet
constexpr uint64_t CLEAR_PED_PROP = 0;              // (ped, slot, p2)  not in ViceHook's table yet
constexpr uint64_t SET_PED_PROP_INDEX = 0;          // (ped, slot, drawable, texture, attach, p5)  not in ViceHook's table yet

// Animations (the two-handed radio hold).
constexpr uint64_t REQUEST_ANIM_DICT = 0xCDE06B4B579D5D52;      // (dict)
constexpr uint64_t HAS_ANIM_DICT_LOADED = 0xFF64BF35D8009017;   // (dict) -> bool
// (ped, dict, anim, blendIn, blendOut, duration, flags, playbackRate, lockX, lockY, lockZ)
constexpr uint64_t TASK_PLAY_ANIM = 0;  // not in ViceHook's table yet
constexpr uint64_t STOP_ANIM_TASK = 0x2BF15FF56800C95E;         // (ped, dict, anim, blendOut)
constexpr uint64_t IS_ENTITY_PLAYING_ANIM = 0x593B6EB7211B62A3;  // (entity, dict, anim, taskFlag) -> bool
constexpr uint64_t CLEAR_FOCUS = 0x1B6C104179335083;  // VI args - ret - (corroborated)

constexpr uint64_t HIDE_HUD_AND_RADAR_THIS_FRAME = 0;  // not in ViceHook's table yet
constexpr uint64_t DISABLE_ALL_CONTROL_ACTIONS = 0;  // (control)  not in ViceHook's table yet
constexpr uint64_t ENABLE_CONTROL_ACTION = 0xA29B3EAACAEDDFDA;        // (control, action, bool)
constexpr uint64_t IS_PAUSE_MENU_ACTIVE = 0;  // not in ViceHook's table yet

constexpr uint64_t SET_AUDIO_FLAG = 0;                       // (name, bool)  not in ViceHook's table yet
constexpr uint64_t SET_MOBILE_RADIO_ENABLED_DURING_GAMEPLAY = 0;  // not in ViceHook's table yet
constexpr uint64_t SET_MOBILE_PHONE_RADIO_STATE = 0;  // not in ViceHook's table yet
constexpr uint64_t IS_MOBILE_PHONE_RADIO_ACTIVE = 0;  // not in ViceHook's table yet
constexpr uint64_t GET_PLAYER_RADIO_STATION_INDEX = 0x3F95236C1750883B;       // 255 = off
constexpr uint64_t GET_NUM_UNLOCKED_RADIO_STATIONS = 0xAF1FE2180E9DF134;  // VI args - ret i (corroborated)
constexpr uint64_t GET_RADIO_STATION_NAME = 0xFB9357464D7135EA;               // (index) -> name
constexpr uint64_t SET_RADIO_TO_STATION_INDEX = 0;  // not in ViceHook's table yet
constexpr uint64_t SET_RADIO_TO_STATION_NAME = 0;            // "OFF" = off  not in ViceHook's table yet
constexpr uint64_t GET_FILENAME_FOR_AUDIO_CONVERSATION = 0;  // label -> text  not in ViceHook's table yet

// (type, pos xyz, dir xyz, rot xyz, scale xyz, r, g, b, a, bob, faceCamera, rotOrder, rotate, txd, txn, onEntities)
constexpr uint64_t DRAW_LIGHT_WITH_RANGE = 0xF206D80B2D261FB3;         // (x, y, z, r, g, b, range, intensity)
constexpr uint64_t DRAW_MARKER = 0;  // not in ViceHook's table yet

constexpr uint64_t START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE = 0x5CE1AA79C886F927;  // VI args vviei ret i (corroborated)
constexpr uint64_t GET_SHAPE_TEST_RESULT = 0xAEF704E212175383;  // VI args iaaaab ret h (corroborated)

// Control actions kept alive while flying, so Esc still pauses the game.
constexpr int INPUT_FRONTEND_PAUSE = 199;
constexpr int INPUT_FRONTEND_PAUSE_ALTERNATE = 200;

}  // namespace nat
