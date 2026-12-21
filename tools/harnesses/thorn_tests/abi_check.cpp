// Compares the layouts of thorn_abi.h with the headers in src/include. The runner compiles this
// file on its own (no link) and only warns when it fails: a failure means that the test's copy
// of the Thorn interface is out of date, or that a name in src changed (then this file needs the
// new name, the test does not).

#include "Thorn/Thorn.h"
#include "Thorn/Controls.h"
#include "ThornInternal.h"

#include "thorn_abi.h"

#define SAME_SIZE(a, b) static_assert(sizeof(a) == sizeof(b), #a " and " #b " differ in size")

SAME_SIZE(abi::EntitySnap, ThornEntitySnap);
SAME_SIZE(abi::EventDesc, ThornEventDesc);
SAME_SIZE(abi::PathEventDesc, ThornPathEventDesc);
SAME_SIZE(abi::CameraProps, ThornCameraProps);
SAME_SIZE(abi::CameraEventDesc, ThornCameraEventDesc);
SAME_SIZE(abi::UserEventDesc, ThornUserEventDesc);
SAME_SIZE(abi::AttachEventDesc, ThornAttachEventDesc);
SAME_SIZE(abi::SoundEventDesc, ThornSoundEventDesc);
SAME_SIZE(abi::SubSceneEventDesc, ThornSubSceneEventDesc);
SAME_SIZE(abi::SubtitleEventDesc, ThornSubtitleEventDesc);
SAME_SIZE(abi::MotionEventDesc, ThornMotionEventDesc);
SAME_SIZE(abi::IkEventDesc, ThornStartIkDesc);
SAME_SIZE(abi::ConnectEventDesc, ThornConnectEventDesc);
SAME_SIZE(abi::SpatialEventDesc, ThornSpatialEventDesc);
SAME_SIZE(abi::LightEventDesc, ThornLightEventDesc);
SAME_SIZE(abi::ReverbEventDesc, ThornReverbEventDesc);
SAME_SIZE(abi::AudioPropEventDesc, ThornAudioPropEventDesc);
SAME_SIZE(abi::PsysPropEventDesc, ThornPsysPropEventDesc);
SAME_SIZE(abi::FogEventDesc, ThornFogEventDesc);
SAME_SIZE(abi::FloorEventDesc, ThornFloorEventDesc);
SAME_SIZE(abi::LightProps, ThornLightProps);
SAME_SIZE(abi::Fog8, ThornFog8);
SAME_SIZE(abi::Audio8, ThornAudio8);
SAME_SIZE(abi::SceneProps, ThornSceneProps);

static_assert(offsetof(abi::EntitySnap, Name) == offsetof(ThornEntitySnap, Name), "EntitySnap.Name");
static_assert(offsetof(abi::EntitySnap, Camera) == offsetof(ThornEntitySnap, Camera), "EntitySnap tail");
static_assert(offsetof(abi::LightProps, D3d) == offsetof(ThornLightProps, D3d), "LightProps.D3d");
static_assert(offsetof(abi::Fog8, Color) == offsetof(ThornFog8, Color), "Fog8.Color");
static_assert(offsetof(abi::SceneProps, Fog) == offsetof(ThornSceneProps, Fog), "SceneProps.Fog");
static_assert(offsetof(abi::MotionEventDesc, Animation) == offsetof(ThornMotionEventDesc, Animation),
              "MotionEventDesc.Animation");
static_assert(offsetof(abi::MotionEventDesc, LockedBone) == offsetof(ThornMotionEventDesc, LockedBone),
              "MotionEventDesc.LockedBone");
static_assert(offsetof(abi::IkEventDesc, EndEffector) == offsetof(ThornStartIkDesc, EndEffector),
              "IkEventDesc.EndEffector");
static_assert(offsetof(abi::SpatialEventDesc, TargetPart) == offsetof(ThornSpatialEventDesc, TargetPart),
              "SpatialEventDesc.TargetPart");
static_assert(offsetof(abi::AttachEventDesc, TargetPart) == offsetof(ThornAttachEventDesc, TargetPart),
              "AttachEventDesc.TargetPart");
static_assert(offsetof(abi::FloorEventDesc, TargetPart) == offsetof(ThornFloorEventDesc, TargetPart),
              "FloorEventDesc.TargetPart");
