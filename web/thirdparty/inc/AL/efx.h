#ifndef AL_EFX_WEB_H
#define AL_EFX_WEB_H

// Minimal vendored OpenAL EFX header for the WEB build only.
//
// emscripten's bundled OpenAL implements core AL 1.1 + ALC but NOT the EFX
// extension (ALC_EXT_EFX). SoundSystemOAL guards every EFX call on
// `_canEAX = alcIsExtensionPresent(dev, "ALC_EXT_EFX")`, which is false here, so
// none of these entry points are ever invoked at runtime. They exist purely so
// the EFX code paths + the reverb-preset table COMPILE. The function prototypes
// resolve to emscripten abort stubs (ERROR_ON_UNDEFINED_SYMBOLS=0) that are never
// called. Enum values mirror openal-soft's efx.h for fidelity but are unused.

#include <AL/al.h>

/* Filter object null type (used for AL_AUXILIARY_SEND_FILTER sends). */
#define AL_FILTER_NULL 0x0000

/* Effect object. */
#define AL_EFFECT_TYPE 0x8001
#define AL_EFFECT_NULL 0x0000
#define AL_EFFECT_EAXREVERB 0x8000

/* Auxiliary effect slot. */
#define AL_EFFECTSLOT_EFFECT 0x0001
#define AL_EFFECTSLOT_NULL 0x0000

/* Source property: auxiliary send. */
#define AL_AUXILIARY_SEND_FILTER 0x20006

/* EAX reverb effect parameters. */
#define AL_EAXREVERB_DENSITY 0x0001
#define AL_EAXREVERB_DIFFUSION 0x0002
#define AL_EAXREVERB_GAIN 0x0003
#define AL_EAXREVERB_GAINHF 0x0004
#define AL_EAXREVERB_GAINLF 0x0005
#define AL_EAXREVERB_DECAY_TIME 0x0006
#define AL_EAXREVERB_DECAY_HFRATIO 0x0007
#define AL_EAXREVERB_DECAY_LFRATIO 0x0008
#define AL_EAXREVERB_REFLECTIONS_GAIN 0x0009
#define AL_EAXREVERB_REFLECTIONS_DELAY 0x000A
#define AL_EAXREVERB_REFLECTIONS_PAN 0x000B
#define AL_EAXREVERB_LATE_REVERB_GAIN 0x000C
#define AL_EAXREVERB_LATE_REVERB_DELAY 0x000D
#define AL_EAXREVERB_LATE_REVERB_PAN 0x000E
#define AL_EAXREVERB_ECHO_TIME 0x000F
#define AL_EAXREVERB_ECHO_DEPTH 0x0010
#define AL_EAXREVERB_MODULATION_TIME 0x0011
#define AL_EAXREVERB_MODULATION_DEPTH 0x0012
#define AL_EAXREVERB_AIR_ABSORPTION_GAINHF 0x0013
#define AL_EAXREVERB_HFREFERENCE 0x0014
#define AL_EAXREVERB_LFREFERENCE 0x0015
#define AL_EAXREVERB_ROOM_ROLLOFF_FACTOR 0x0016
#define AL_EAXREVERB_DECAY_HFLIMIT 0x0017

/* EAX reverb parameter ranges (used for clamping when scaling presets). */
#define AL_EAXREVERB_MIN_DENSITY 0.0f
#define AL_EAXREVERB_MAX_DENSITY 1.0f
#define AL_EAXREVERB_MIN_DECAY_TIME 0.1f
#define AL_EAXREVERB_MAX_DECAY_TIME 20.0f

typedef struct
{
    float flDensity;
    float flDiffusion;
    float flGain;
    float flGainHF;
    float flGainLF;
    float flDecayTime;
    float flDecayHFRatio;
    float flDecayLFRatio;
    float flReflectionsGain;
    float flReflectionsDelay;
    float flReflectionsPan[3];
    float flLateReverbGain;
    float flLateReverbDelay;
    float flLateReverbPan[3];
    float flEchoTime;
    float flEchoDepth;
    float flModulationTime;
    float flModulationDepth;
    float flAirAbsorptionGainHF;
    float flHFReference;
    float flLFReference;
    float flRoomRolloffFactor;
    int iDecayHFLimit;
} EFXEAXREVERBPROPERTIES, *LPEFXEAXREVERBPROPERTIES;

#ifdef __cplusplus
extern "C"
{
#endif

/* EFX entry points — declared so the (guarded, never-executed) EFX code compiles
 * and so OpenALRuntime can take their address. emscripten provides no definitions;
 * the linker emits abort stubs that are never reached on web. */
extern void alGenEffects(ALsizei n, ALuint* effects);
extern void alDeleteEffects(ALsizei n, const ALuint* effects);
extern void alEffecti(ALuint effect, ALenum param, ALint iValue);
extern void alEffectf(ALuint effect, ALenum param, ALfloat flValue);
extern void alEffectfv(ALuint effect, ALenum param, const ALfloat* pflValues);
extern void alGenAuxiliaryEffectSlots(ALsizei n, ALuint* effectslots);
extern void alDeleteAuxiliaryEffectSlots(ALsizei n, const ALuint* effectslots);
extern void alAuxiliaryEffectSloti(ALuint effectslot, ALenum param, ALint iValue);

#ifdef __cplusplus
}
#endif

#endif /* AL_EFX_WEB_H */
