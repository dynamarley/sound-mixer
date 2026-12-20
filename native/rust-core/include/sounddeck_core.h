#pragma once
/*
 * SoundDeck native audio engine C ABI.
 *
 * Ownership: sd_engine_create returns a handle owned by the caller; release it
 * with sd_engine_destroy. Callbacks run on the engine's single worker thread.
 * Strings/arrays passed to callbacks are borrowed for the duration of the call
 * and must be copied if retained. Session ids identify an application and are
 * stable across refreshes and restarts.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct SoundDeckEngine SoundDeckEngine;
typedef struct SoundDeckSessionInfo { uint64_t id; uint32_t process_id; const uint16_t* app_name; const uint16_t* executable_path; const uint16_t* icon_key; float volume; bool muted; bool active; } SoundDeckSessionInfo;
/* volume/muted are the endpoint master volume (0..1) and mute state. */
typedef struct SoundDeckDeviceInfo { const uint16_t* id; const uint16_t* name; bool is_default; float volume; bool muted; } SoundDeckDeviceInfo;
typedef enum SoundDeckError { SOUNDDECK_OK=0, SOUNDDECK_INVALID_ARGUMENT=1, SOUNDDECK_ENGINE_UNAVAILABLE=2, SOUNDDECK_OPERATION_FAILED=3, SOUNDDECK_PANIC=4 } SoundDeckError;
typedef void (__cdecl *SoundDeckSessionCallback)(const SoundDeckSessionInfo* items, size_t count, void* user_data);
typedef void (__cdecl *SoundDeckDeviceCallback)(const SoundDeckDeviceInfo* items, size_t count, void* user_data);
typedef void (__cdecl *SoundDeckErrorCallback)(int32_t code, void* user_data);

/* Starts the engine; returns NULL on failure. */
__declspec(dllimport) SoundDeckEngine* __cdecl sd_engine_create(SoundDeckSessionCallback, SoundDeckDeviceCallback, SoundDeckErrorCallback, void* user_data);
/* Stops the worker and frees all resources. No callback runs after it returns. */
__declspec(dllimport) void __cdecl sd_engine_destroy(SoundDeckEngine*);
/* Queues a 0..1 volume change for all sessions of an application. */
__declspec(dllimport) SoundDeckError __cdecl sd_engine_set_volume(SoundDeckEngine*, uint64_t session_id, float value);
/* Queues a mute change for all sessions of an application. */
__declspec(dllimport) SoundDeckError __cdecl sd_engine_set_mute(SoundDeckEngine*, uint64_t session_id, bool muted);
/* Makes this render endpoint (UTF-16 id from the device callback, copied before
 * return) the Windows default output for all roles. Asynchronous. */
__declspec(dllimport) SoundDeckError __cdecl sd_engine_set_default_device(SoundDeckEngine*, const uint16_t* device_id);
/* Queues a 0..1 master volume change for the default output device. */
__declspec(dllimport) SoundDeckError __cdecl sd_engine_set_master_volume(SoundDeckEngine*, float value);
/* Queues a mute change for the default output device. */
__declspec(dllimport) SoundDeckError __cdecl sd_engine_set_master_mute(SoundDeckEngine*, bool muted);
/* Number of applications in the latest snapshot. */
__declspec(dllimport) size_t __cdecl sd_engine_session_count(const SoundDeckEngine*);
#ifdef __cplusplus
}
#endif
