// thorn_replay.exe: the Thorn replay test (T1). It loads one stock scene script through
// Thorn.dll, attaches stub objects that implement the entity control interfaces, plays the scene
// on a fixed schedule and writes a text log of:
//   - every entity record and every event record the script engine hands out,
//   - every call Thorn makes into a stub, with its arguments (floats exact),
//   - the tick schedule (clock and play state after each tick),
//   - the text Thorn's Save writes,
//   - the warnings Thorn writes through g_Fdump.
// Two runs with different builds of Thorn.dll must give the same log. The program loads only
// dacom.dll, x86math.dll and Thorn.dll from the folder given with --bin.
//
// Usage: thorn_replay.exe --bin <folder> --data <DATA folder> --profile client|extended
//                         [--out <log>] <scene path relative to DATA>
// It prints "hash <sha256 of the log> lines <n> bytes <n>"; with --out it also writes the log.
//
// Profiles:
//   client    the stubs answer the nine control interfaces freelancer.exe's Thorn objects
//             answer (compound, sound, IK, transform, camera, D3D light, particles, fog,
//             reverb), and are attached to the entity types freelancer.exe attaches
//             (GFScript::Spawn): every type but HARDPOINT, SUB_SCENE and MOTION_PATH. The
//             camera's SetAspect and GetAspect fail, as in freelancer.exe.
//   extended  the stubs answer every control interface except the D3D light one, so the
//             ILightControl branches run; every entity type but MOTION_PATH is attached
//             (a MOTION_PATH keeps the path object of its record); the engine gets a COM
//             context, so USER_EVENT events are created.

#include "thorn_common.h"

#include <excpt.h>

#include <algorithm>
#include <cstdlib>
#include <memory>

using namespace abi;
using namespace thorn_test;

namespace
{
    Log g_Log;
    PointerNames g_Pointers;
    IScriptEngine* g_Engine = nullptr;

    enum Profile
    {
        PROFILE_CLIENT,
        PROFILE_EXTENDED,
    };
    Profile g_Profile = PROFILE_CLIENT;

    // The client's camera answer for the aspect slots (THORN_SLOT_NOT_IMPLEMENTED).
    const Genresult SLOT_NOT_IMPLEMENTED = -7;

    // The duration a sub-scene stub reports.
    const int STUB_SUB_SCENE_DURATION_MS = 2500;

    void FlushFdump()
    {
        for (const std::string& line : FdumpLines())
            g_Log.Line("%s", line.c_str());
        FdumpLines().clear();
    }

    // ------------------------------------------------------------------------------------
    // Record dumps
    // ------------------------------------------------------------------------------------

    std::string IntText(int value)
    {
        char text[16];
        std::snprintf(text, sizeof(text), "%d", value);
        return text;
    }

    std::string HexText(unsigned int value)
    {
        char text[16];
        std::snprintf(text, sizeof(text), "0x%x", value);
        return text;
    }

    std::string CurveText(IParamCurve* curve)
    {
        bool isNew = false;
        std::string name = g_Pointers.Name("curve", curve, &isNew);
        if (!isNew)
            return name;
        // The first time a curve appears, its keys follow its name.
        name += "{class=" + QuotedText(curve->GetClassID());
        name += " name=" + QuotedText(curve->GetDisplayName());
        const unsigned int count = curve->GetKeyCount();
        name += " keys=" + IntText((int)count);
        for (unsigned int index = 0; index < count; ++index)
        {
            const int id = curve->GetKeyID((int)index);
            float key[4] = {};
            const bool ok = curve->ReadKey(id, &key[0], &key[1], &key[2], &key[3]);
            name += " " + IntText(id) + (ok ? ":" : "!:") + FloatsText(key, 4);
        }
        name += "}";
        return name;
    }

    std::string PathText(IPersistString* path)
    {
        bool isNew = false;
        std::string name = g_Pointers.Name("path", path, &isNew);
        if (!isNew)
            return name;
        const unsigned long size = path->EstimateSize();
        std::vector<char> buffer(size + 16, '\0');
        const Genresult result = path->Save(buffer.data(), size);
        buffer[size] = '\0';
        name += "{size=" + IntText((int)size) + " save=" + IntText((int)result) + " text=" +
                QuotedText(buffer.data()) + "}";
        return name;
    }

    std::string LightPropsText(const LightProps& light)
    {
        std::string out = "color=" + IntsText(light.Color, 3);
        out += " dir=" + VectorText(&light.Direction);
        out += " range=" + FloatText(light.ScriptRange);
        out += " cutoff=" + FloatText(light.ScriptCutoff);
        out += " on=" + IntText(light.On) + " inf=" + IntText(light.Infinite);
        const D3DLight8& d3d = light.D3d;
        out += " d3d.type=" + IntText(d3d.Type);
        out += " diffuse=" + FloatsText(d3d.Diffuse, 4);
        out += " specular=" + FloatsText(d3d.Specular, 4);
        out += " ambient=" + FloatsText(d3d.Ambient, 4);
        out += " pos=" + VectorText(&d3d.Position);
        out += " dir=" + VectorText(&d3d.Direction);
        out += " range=" + FloatText(d3d.Range) + " falloff=" + FloatText(d3d.Falloff);
        out += " atten=" + FloatsText(d3d.Attenuation, 3);
        out += " theta=" + FloatText(d3d.Theta) + " phi=" + FloatText(d3d.Phi);
        return out;
    }

    std::string Fog8Text(const Fog8& fog)
    {
        std::string out = "on=" + IntText(fog.On) + " table=" + IntText(fog.Table);
        out += " color=" + IntsText(fog.Color, 3) + " mode=" + IntText((int)fog.Mode);
        out += " start=" + FloatText(fog.Start) + " end=" + FloatText(fog.End);
        out += " density=" + FloatText(fog.Density);
        return out;
    }

    std::string Audio8Text(const Audio8& audio)
    {
        std::string out = "atten=" + FloatText(audio.Attenuation) + " pan=" + FloatText(audio.Pan);
        out += " dmin=" + FloatText(audio.Dmin) + " dmax=" + FloatText(audio.Dmax);
        out += " ain=" + IntText(audio.Ain) + " aout=" + IntText(audio.Aout);
        out += " atout=" + FloatText(audio.Atout) + " rmix=" + FloatText(audio.Rmix);
        return out;
    }

    // Copies the fields whose bit is set in mask (bit i: the i-th Audio8 field).
    void CopyMaskedAudio(Audio8* to, const Audio8& from, int mask)
    {
        if ((mask & 0x01) != 0)
            to->Attenuation = from.Attenuation;
        if ((mask & 0x02) != 0)
            to->Pan = from.Pan;
        if ((mask & 0x04) != 0)
            to->Dmin = from.Dmin;
        if ((mask & 0x08) != 0)
            to->Dmax = from.Dmax;
        if ((mask & 0x10) != 0)
            to->Ain = from.Ain;
        if ((mask & 0x20) != 0)
            to->Aout = from.Aout;
        if ((mask & 0x40) != 0)
            to->Atout = from.Atout;
        if ((mask & 0x80) != 0)
            to->Rmix = from.Rmix;
    }

    std::string EntitySnapText(const EntitySnap* snap)
    {
        if (snap == nullptr)
            return "null";
        std::string out = "type=" + IntText(snap->Type) + " flags=" + HexText((unsigned)snap->Flags);
        out += " name=" + QuotedText(snap->Name) + " template=" + QuotedText(snap->TemplateName);
        out += " lt=" + IntText(snap->LtGrp) + " srt=" + IntText(snap->SrtGrp) +
               " usr=" + IntText(snap->UsrFlg);
        out += " pos=" + VectorText(&snap->Pos) + " orient=" + MatrixText(&snap->Orient);
        switch (snap->Type)
        {
        case ENTITY_CAMERA:
        case ENTITY_MONITOR:
            out += " camera=" + FloatsText(&snap->Camera.Fovh, 4);
            break;
        case ENTITY_COMPOUND:
        case ENTITY_DEFORMABLE:
            out += " floor=" + FloatText(snap->FloorHeight);
            break;
        case ENTITY_LIGHT:
            out += " " + LightPropsText(snap->Light);
            break;
        case ENTITY_SOUND:
            out += " " + Audio8Text(snap->Audio);
            break;
        case ENTITY_PSYS:
            out += " sparam=" + FloatText(snap->PsysSparam);
            break;
        case ENTITY_SCENE:
        case ENTITY_SUB_SCENE:
        {
            const SceneProps& scene = snap->Scene;
            out += " ambient=" + IntsText(scene.Ambient, 3);
            out += " duration=" + IntText(scene.DurationMs);
            out += " start=" + IntText(scene.StartMs);
            out += " up=" + IntText((int)scene.UpAxis) + " front=" + IntText((int)scene.FrontAxis);
            out += " fog: " + Fog8Text(scene.Fog);
            break;
        }
        case ENTITY_MOTION_PATH:
            out += " path_type=" + QuotedText(snap->MotionPath.PathType);
            out += " path=" + PathText(snap->MotionPath.MotionPath);
            break;
        default:
            break;
        }
        return out;
    }

    std::string EventDescText(const EventDesc* desc)
    {
        if (desc == nullptr)
            return "null";
        std::string out = "type=" + IntText(desc->Type) + " start=" + IntText(desc->StartMs);
        out += " flags=" + HexText((unsigned)desc->Flags) + " eflags=" + HexText((unsigned)desc->EventFlags);
        out += " f10=" + IntText(desc->Field10) + " id=" + IntText(desc->UniqueID);
        out += " dur=" + IntText(desc->DurationMs);
        out += " prim=" + IntText(desc->PrimaryIndex) + " sec=" + IntText(desc->SecondaryIndex);
        out += " curve=" + CurveText(desc->ParamCurve);
        out += " period=" + IntText(desc->ParamCurvePeriod);
        switch (desc->Type)
        {
        case EVENT_USER:
            out += " payload=" + HexText(static_cast<const UserEventDesc*>(desc)->ExternalPayloadWord);
            break;
        case EVENT_START_SOUND:
            out += " sound_start=" + IntText(static_cast<const SoundEventDesc*>(desc)->SoundStartTime);
            break;
        case EVENT_LIGHT_PROP_ANIM:
        {
            const LightEventDesc* light = static_cast<const LightEventDesc*>(desc);
            out += " mask=" + HexText((unsigned)light->Mask) + " " + LightPropsText(light->Target);
            break;
        }
        case EVENT_CAMERA_PROP_ANIM:
        {
            const CameraEventDesc* camera = static_cast<const CameraEventDesc*>(desc);
            out += " mask=" + HexText((unsigned)camera->Mask) + " target=" + FloatsText(camera->Target, 4);
            break;
        }
        case EVENT_PATH_ANIM:
        {
            const PathEventDesc* path = static_cast<const PathEventDesc*>(desc);
            out += " percent=" + FloatsText(&path->StartPercent, 3);
            out += " offset=" + VectorText(&path->Offset);
            out += " up=" + IntText(path->LookAtUpAxis) + " front=" + IntText(path->LookAtFrontAxis);
            break;
        }
        case EVENT_SPATIAL_PROP_ANIM:
        {
            const SpatialEventDesc* spatial = static_cast<const SpatialEventDesc*>(desc);
            out += " mask=" + HexText((unsigned)spatial->Mask);
            out += " orient=" + MatrixText(&spatial->Orient) + " pos=" + VectorText(&spatial->Position);
            out += " quat=" + FloatsText(&spatial->Rotation.w, 4);
            out += " axisrot=" + FloatText(spatial->AxisRotAngle) + "," + IntText(spatial->AxisRotAxis);
            out += " target_part=" + QuotedText(spatial->TargetPart);
            out += " target_type=" + IntText(spatial->TargetType);
            break;
        }
        case EVENT_ATTACH_ENTITY:
        {
            const AttachEventDesc* attach = static_cast<const AttachEventDesc*>(desc);
            out += " offset=" + VectorText(&attach->Offset);
            out += " target_type=" + IntText(attach->TargetType);
            out += " up=" + IntText(attach->UpAxis) + " front=" + IntText(attach->FrontAxis);
            out += " target_part=" + QuotedText(attach->TargetPart);
            break;
        }
        case EVENT_CONNECT_HARDPOINTS:
        {
            const ConnectEventDesc* connect = static_cast<const ConnectEventDesc*>(desc);
            out += " hardpoint=" + QuotedText(connect->Hardpoint);
            out += " parent_hardpoint=" + QuotedText(connect->ParentHardpoint);
            break;
        }
        case EVENT_START_MOTION:
        {
            const MotionEventDesc* motion = static_cast<const MotionEventDesc*>(desc);
            out += " start_time=" + FloatText(motion->StartTime);
            out += " trans_time=" + FloatText(motion->TransTime);
            out += " time_scale=" + FloatText(motion->TimeScale);
            out += " weight=" + FloatText(motion->Weight);
            out += " animation=" + QuotedText(motion->Animation);
            out += " f40=" + IntText(motion->Field40);
            out += " heading=" + FloatText(motion->Heading);
            out += " locked_bone=" + QuotedText(motion->LockedBone);
            out += " trans_scale=" + FloatText(motion->TransScale);
            out += " f50=" + IntText(motion->Field50);
            break;
        }
        case EVENT_START_IK:
        {
            const IkEventDesc* ik = static_cast<const IkEventDesc*>(desc);
            out += " key=" + g_Pointers.Name("key", ik->Key);
            out += " count_to_root=" + IntText(ik->CountToRoot);
            out += " up=" + IntText(ik->LookAtUpAxis) + " front=" + IntText(ik->LookAtFrontAxis);
            out += " damping=" + FloatText(ik->Damping);
            out += " point_at=" + IntText(ik->PointAt) + " move_to=" + IntText(ik->MoveTo);
            out += " transition=" + FloatText(ik->TransitionDuration);
            out += " end_effector=" + QuotedText(ik->EndEffector);
            out += " target_part=" + QuotedText(ik->TargetPart);
            out += " target_type=" + IntText(ik->TargetType);
            break;
        }
        case EVENT_START_SUB_SCENE:
            out += " start_time=" + FloatText(static_cast<const SubSceneEventDesc*>(desc)->StartTime);
            break;
        case EVENT_PSYS_PROP_ANIM:
        {
            const PsysPropEventDesc* psys = static_cast<const PsysPropEventDesc*>(desc);
            out += " mask=" + HexText((unsigned)psys->Mask) + " sparam=" + FloatText(psys->Sparam);
            break;
        }
        case EVENT_AUDIO_PROP_ANIM:
        {
            const AudioPropEventDesc* audio = static_cast<const AudioPropEventDesc*>(desc);
            out += " mask=" + HexText((unsigned)audio->Mask) + " " +
                   Audio8Text(audio->Target);
            break;
        }
        case EVENT_FOG_PROP_ANIM:
        {
            const FogEventDesc* fog = static_cast<const FogEventDesc*>(desc);
            out += " mask=" + HexText((unsigned)fog->Mask) + " " + Fog8Text(fog->Target);
            break;
        }
        case EVENT_REVERB_PROP_ANIM:
        {
            const ReverbEventDesc* reverb = static_cast<const ReverbEventDesc*>(desc);
            out += " mask=" + HexText((unsigned)reverb->Mask);
            out += " env=" + IntText((int)reverb->Target.Environment);
            out += " vol=" + FloatText(reverb->Target.Volume) + " decay=" + FloatText(reverb->Target.Decay);
            out += " damping=" + FloatText(reverb->Target.Damping);
            break;
        }
        case EVENT_FLOOR_HEIGHT_ANIM:
        {
            const FloorEventDesc* floor = static_cast<const FloorEventDesc*>(desc);
            out += " floor=" + FloatText(floor->FloorHeight);
            out += " target_part=" + QuotedText(floor->TargetPart);
            out += " target_type=" + IntText(floor->TargetType);
            break;
        }
        case EVENT_SUBTITLE:
            out += " strid=" + IntText((int)static_cast<const SubtitleEventDesc*>(desc)->Strid);
            break;
        default:
            break;
        }
        return out;
    }

    // ------------------------------------------------------------------------------------
    // Stub objects
    // ------------------------------------------------------------------------------------

    enum Facet
    {
        FACET_GEO,
        FACET_CAMERA,
        FACET_SCRIPT,
        FACET_COMPOUND,
        FACET_IK,
        FACET_LIGHT,
        FACET_D3D_LIGHT,
        FACET_FOG,
        FACET_REVERB,
        FACET_PSYS,
        FACET_SOUND,
        FACET_SUBTITLE,
        FACET_USER_EVENT,
        FACET_COUNT,
    };

    const char* const FACET_IIDS[FACET_COUNT] = {
        IID_IGeoTransformControl, IID_ICameraControl, IID_IScriptControl, IID_ICompoundControl,
        IID_IIKControl, IID_ILightControl, IID_ID3DLightControl, IID_IFogControl,
        IID_IReverbControl, IID_IPSysControl, IID_ISoundControl, IID_ISubtitleControl,
        IID_IUserEventControl,
    };

    const char* const FACET_NAMES[FACET_COUNT] = {
        "Geo", "Camera", "Script", "Compound", "Ik", "Light", "D3dLight", "Fog", "Reverb",
        "Psys", "Sound", "Subtitle", "User",
    };

    bool ProfileAnswers(Facet facet)
    {
        if (g_Profile == PROFILE_CLIENT)
        {
            switch (facet)
            {
            case FACET_COMPOUND:
            case FACET_SOUND:
            case FACET_IK:
            case FACET_GEO:
            case FACET_CAMERA:
            case FACET_D3D_LIGHT:
            case FACET_PSYS:
            case FACET_FOG:
            case FACET_REVERB:
                return true;
            default:
                return false;
            }
        }
        return facet != FACET_D3D_LIGHT;
    }

    bool ProfileAttaches(int entityType)
    {
        if (entityType == ENTITY_MOTION_PATH)
            return false;
        if (g_Profile == PROFILE_CLIENT)
            return entityType != ENTITY_HARDPOINT && entityType != ENTITY_SUB_SCENE;
        return true;
    }

    class StubEntity;

    // The state a stub keeps: what a Set call stored, what a Get call returns.
    struct StubState
    {
        Vector Position = {};
        Matrix Orientation = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
        float FloorHeight = 0.0f;
        float Camera[4] = {};          // fov, aspect, near, far
        int LightColor[3] = {};
        Vector LightDirection = {};
        float LightRange = 0.0f;
        float LightCutoff = 0.0f;
        int LightOn = 0;
        int LightInfinite = 0;
        D3DLight8 D3d = {};
        int D3dOn = 0;
        Vector D3dDirection = {};
        Fog8 Fog = {};
        Reverb4 Reverb = {0, 0.0f, 1.0f, 0.5f};
        float Sparam = 0.0f;
        float Attenuation = 0.0f;
        float Pan = 0.0f;
        Audio8 Audio = {};
    };

    // Each facet is its own object, so that methods with the same name on two interfaces stay
    // apart. QueryInterface, AddRef and Release go to the entity.
    template<typename Interface>
    class FacetBase : public Interface
    {
    public:
        StubEntity* Owner = nullptr;
        Facet Kind = FACET_GEO;

        Genresult __stdcall QueryInterface(const char* iid, void** out) override;
        unsigned long __stdcall AddRef() override;
        unsigned long __stdcall Release() override;

    protected:
        void Call(const char* method, const std::string& args = std::string());
        StubState& State();
    };

    class GeoFacet;
    class CameraFacet;
    class ScriptFacet;
    class CompoundFacet;
    class IkFacet;
    class LightFacet;
    class D3dLightFacet;
    class FogFacet;
    class ReverbFacet;
    class PsysFacet;
    class SoundFacet;
    class SubtitleFacet;
    class UserEventFacet;

    class GeoFacet final : public FacetBase<IGeoTransformControl>
    {
    public:
        Genresult __stdcall SetPosition(const Vector* value) override
        {
            Call("SetPosition", VectorText(value));
            State().Position = *value;
            return GR_OK;
        }
        Genresult __stdcall SetOrientation(const Matrix* value) override
        {
            Call("SetOrientation", MatrixText(value));
            State().Orientation = *value;
            return GR_OK;
        }
        Genresult __stdcall GetPosition(Vector* out) override
        {
            *out = State().Position;
            Call("GetPosition", VectorText(out));
            return GR_OK;
        }
        Genresult __stdcall GetOrientation(Matrix* out) override
        {
            *out = State().Orientation;
            Call("GetOrientation", MatrixText(out));
            return GR_OK;
        }
    };

    class CameraFacet final : public FacetBase<ICameraControl>
    {
    public:
        Genresult __stdcall SetFov(const float* value) override { return Set("SetFov", 0, value); }
        Genresult __stdcall CameraSlot4(void*) override
        {
            Call("Slot4");
            return SLOT_NOT_IMPLEMENTED;
        }
        Genresult __stdcall SetAspect(const float* value) override
        {
            if (g_Profile == PROFILE_CLIENT)
            {
                Call("SetAspect", "not_implemented");
                return SLOT_NOT_IMPLEMENTED;
            }
            return Set("SetAspect", 1, value);
        }
        Genresult __stdcall SetNear(const float* value) override { return Set("SetNear", 2, value); }
        Genresult __stdcall SetFar(const float* value) override { return Set("SetFar", 3, value); }
        Genresult __stdcall GetFov(float* out) override { return Get("GetFov", 0, out); }
        Genresult __stdcall CameraSlot9(void*) override
        {
            Call("Slot9");
            return SLOT_NOT_IMPLEMENTED;
        }
        Genresult __stdcall GetAspect(float* out) override
        {
            if (g_Profile == PROFILE_CLIENT)
            {
                Call("GetAspect", "not_implemented");
                return SLOT_NOT_IMPLEMENTED;
            }
            return Get("GetAspect", 1, out);
        }
        Genresult __stdcall GetNear(float* out) override { return Get("GetNear", 2, out); }
        Genresult __stdcall GetFar(float* out) override { return Get("GetFar", 3, out); }

    private:
        Genresult Set(const char* method, int slot, const float* value)
        {
            Call(method, FloatText(*value));
            State().Camera[slot] = *value;
            return GR_OK;
        }
        Genresult Get(const char* method, int slot, float* out)
        {
            *out = State().Camera[slot];
            Call(method, FloatText(*out));
            return GR_OK;
        }
    };

    class ScriptFacet final : public FacetBase<IScriptControl>
    {
    public:
        Genresult __stdcall Start(int arg) override
        {
            Call("Start", IntText(arg));
            return GR_OK;
        }
        Genresult __stdcall Tick(int dt) override
        {
            Call("Tick", IntText(dt));
            return GR_OK;
        }
        Genresult __stdcall Stop() override
        {
            Call("Stop");
            return GR_OK;
        }
        int __stdcall GetDuration() override
        {
            Call("GetDuration", IntText(STUB_SUB_SCENE_DURATION_MS));
            return STUB_SUB_SCENE_DURATION_MS;
        }
    };

    // A deterministic frame for a hardpoint or part name: one of four exact rotations and a
    // translation on a quarter-unit grid, picked by a hash of the target type and the name.
    void StubHardpointXform(int entityIndex, int targetType, const char* name, Transform* out)
    {
        unsigned int hash = 2166136261u ^ (unsigned int)entityIndex;
        hash = (hash ^ (unsigned int)targetType) * 16777619u;
        for (const char* cursor = name != nullptr ? name : ""; *cursor != 0; ++cursor)
            hash = (hash ^ (unsigned char)*cursor) * 16777619u;
        static const Matrix ROTATIONS[4] = {
            {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}},
            {{{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}}},
            {{{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}},
            {{{0.6f, 0, -0.8f}, {0, 1, 0}, {0.8f, 0, 0.6f}}},
        };
        out->rotation = ROTATIONS[hash & 3];
        out->translation.x = (float)((int)((hash >> 2) % 200) - 100) * 0.25f;
        out->translation.y = (float)((int)((hash >> 10) % 200) - 100) * 0.25f;
        out->translation.z = (float)((int)((hash >> 18) % 200) - 100) * 0.25f;
    }

    class CompoundFacet final : public FacetBase<ICompoundControl>
    {
    public:
        Genresult __stdcall StartMotion(void* desc) override
        {
            Call("StartMotion", EventDescText(static_cast<EventDesc*>(desc)));
            return GR_OK;
        }
        Genresult __stdcall StopMotion(void* desc) override
        {
            Call("StopMotion", EventDescText(static_cast<EventDesc*>(desc)));
            return GR_OK;
        }
        Genresult __stdcall SetFloorHeight(float height) override
        {
            Call("SetFloorHeight", FloatText(height));
            State().FloorHeight = height;
            return GR_OK;
        }
        Genresult __stdcall AdvanceTime(int delta) override
        {
            Call("AdvanceTime", IntText(delta));
            return GR_OK;
        }
        Genresult __stdcall ConnectHardpoints(void* desc) override
        {
            Call("ConnectHardpoints", EventDescText(static_cast<EventDesc*>(desc)));
            return GR_OK;
        }
        Genresult __stdcall DisconnectHardpoints(void* desc) override
        {
            Call("DisconnectHardpoints", EventDescText(static_cast<EventDesc*>(desc)));
            return GR_OK;
        }
        Genresult __stdcall GetHardpointXform(int targetType, const char* name,
                                              Transform* out) override;
        Genresult __stdcall GetFloorHeight(float* out) override
        {
            *out = State().FloorHeight;
            Call("GetFloorHeight", FloatText(*out));
            return GR_OK;
        }
        Genresult __stdcall SetTransform(const Transform* value) override
        {
            Call("SetTransform", TransformText(value));
            State().Orientation = value->rotation;
            State().Position = value->translation;
            return GR_OK;
        }
        Genresult __stdcall GetTransform(Transform* out) override
        {
            out->rotation = State().Orientation;
            out->translation = State().Position;
            Call("GetTransform", TransformText(out));
            return GR_OK;
        }
    };

    class IkFacet final : public FacetBase<IIKControl>
    {
    public:
        Genresult __stdcall StartIk(void* desc, Vector* position, Matrix* orient) override
        {
            Call("StartIk", EventDescText(static_cast<EventDesc*>(desc)) + " pos=" +
                                VectorText(position) + " orient=" + MatrixText(orient));
            return GR_OK;
        }
        Genresult __stdcall StopIk(void* desc) override
        {
            Call("StopIk", EventDescText(static_cast<EventDesc*>(desc)));
            return GR_OK;
        }
        Genresult __stdcall UpdateIk(void* desc, Vector* position, Matrix* orient) override
        {
            Call("UpdateIk", "key=" + g_Pointers.Name("key", static_cast<IkEventDesc*>(desc)->Key) +
                                 " pos=" + VectorText(position) + " orient=" + MatrixText(orient));
            return GR_OK;
        }
    };

    class LightFacet final : public FacetBase<ILightControl>
    {
    public:
        Genresult __stdcall SetColor(int* rgb) override
        {
            Call("SetColor", IntsText(rgb, 3));
            std::memcpy(State().LightColor, rgb, sizeof(State().LightColor));
            return GR_OK;
        }
        Genresult __stdcall SetDirection(Vector* dir) override
        {
            Call("SetDirection", VectorText(dir));
            State().LightDirection = *dir;
            return GR_OK;
        }
        Genresult __stdcall SetRange(float value) override
        {
            Call("SetRange", FloatText(value));
            State().LightRange = value;
            return GR_OK;
        }
        Genresult __stdcall SetCutoff(float value) override
        {
            Call("SetCutoff", FloatText(value));
            State().LightCutoff = value;
            return GR_OK;
        }
        Genresult __stdcall SetOn(int on) override
        {
            Call("SetOn", IntText(on));
            State().LightOn = on;
            return GR_OK;
        }
        Genresult __stdcall SetInfinite(int value) override
        {
            Call("SetInfinite", IntText(value));
            State().LightInfinite = value;
            return GR_OK;
        }
        Genresult __stdcall GetColor(int* out) override
        {
            std::memcpy(out, State().LightColor, sizeof(State().LightColor));
            Call("GetColor", IntsText(out, 3));
            return GR_OK;
        }
        Genresult __stdcall GetDirection(Vector* out) override
        {
            *out = State().LightDirection;
            Call("GetDirection", VectorText(out));
            return GR_OK;
        }
        Genresult __stdcall GetRange(float* out) override
        {
            *out = State().LightRange;
            Call("GetRange", FloatText(*out));
            return GR_OK;
        }
        Genresult __stdcall GetCutoff(float* out) override
        {
            *out = State().LightCutoff;
            Call("GetCutoff", FloatText(*out));
            return GR_OK;
        }
        Genresult __stdcall GetOn(int* out) override
        {
            *out = State().LightOn;
            Call("GetOn", IntText(*out));
            return GR_OK;
        }
        Genresult __stdcall GetInfinite(int* out) override
        {
            *out = State().LightInfinite;
            Call("GetInfinite", IntText(*out));
            return GR_OK;
        }
        Genresult __stdcall Slot15() override { return Unused("Slot15"); }
        Genresult __stdcall Slot16(void*) override { return Unused("Slot16"); }
        Genresult __stdcall Slot17(void*) override { return Unused("Slot17"); }
        Genresult __stdcall Slot18(void*) override { return Unused("Slot18"); }
        Genresult __stdcall Slot19(void*) override { return Unused("Slot19"); }

    private:
        Genresult Unused(const char* name)
        {
            Call(name);
            return GR_GENERIC;
        }
    };

    std::string D3dLightText(const D3DLight8& d3d)
    {
        LightProps props = {};
        props.D3d = d3d;
        std::string text = LightPropsText(props);
        // Only the D3D part: drop the leading script fields, which are zero here.
        const size_t start = text.find("d3d.type=");
        return start == std::string::npos ? text : text.substr(start);
    }

    class D3dLightFacet final : public FacetBase<ID3DLightControl>
    {
    public:
        Genresult __stdcall SetOn(int on) override
        {
            Call("SetOn", IntText(on));
            State().D3dOn = on;
            return GR_OK;
        }
        Genresult __stdcall SetLight(const void* light) override
        {
            const D3DLight8* d3d = static_cast<const D3DLight8*>(light);
            Call("SetLight", D3dLightText(*d3d));
            State().D3d = *d3d;
            return GR_OK;
        }
        Genresult __stdcall SetDirection(Vector* dir) override
        {
            Call("SetDirection", VectorText(dir));
            State().D3dDirection = *dir;
            return GR_OK;
        }
        Genresult __stdcall GetOn(int* out) override
        {
            *out = State().D3dOn;
            Call("GetOn", IntText(*out));
            return GR_OK;
        }
        Genresult __stdcall GetLight(void* out) override
        {
            std::memcpy(out, &State().D3d, sizeof(D3DLight8));
            Call("GetLight", D3dLightText(State().D3d));
            return GR_OK;
        }
        Genresult __stdcall GetDirection(Vector* out) override
        {
            *out = State().D3dDirection;
            Call("GetDirection", VectorText(out));
            return GR_OK;
        }
    };

    class FogFacet final : public FacetBase<IFogControl>
    {
    public:
        Genresult __stdcall SetOn(unsigned char on) override
        {
            Call("SetOn", IntText(on));
            State().Fog.On = on;
            return GR_OK;
        }
        Genresult __stdcall GetOn(unsigned char* out) override
        {
            *out = State().Fog.On;
            Call("GetOn", IntText(*out));
            return GR_OK;
        }
        Genresult __stdcall SetColor(const int* rgb) override
        {
            Call("SetColor", IntsText(rgb, 3));
            std::memcpy(State().Fog.Color, rgb, sizeof(State().Fog.Color));
            return GR_OK;
        }
        Genresult __stdcall GetColor(int* out) override
        {
            std::memcpy(out, State().Fog.Color, sizeof(State().Fog.Color));
            Call("GetColor", IntsText(out, 3));
            return GR_OK;
        }
        Genresult __stdcall SetRange(float start, float end, float density) override
        {
            const float values[3] = {start, end, density};
            Call("SetRange", FloatsText(values, 3));
            State().Fog.Start = start;
            State().Fog.End = end;
            State().Fog.Density = density;
            return GR_OK;
        }
        Genresult __stdcall GetRange(float* start, float* end, float* density) override
        {
            *start = State().Fog.Start;
            *end = State().Fog.End;
            *density = State().Fog.Density;
            const float values[3] = {*start, *end, *density};
            Call("GetRange", FloatsText(values, 3));
            return GR_OK;
        }
        Genresult __stdcall SetTableMode(unsigned char table, unsigned int mode) override
        {
            Call("SetTableMode", IntText(table) + "," + IntText((int)mode));
            State().Fog.Table = table;
            State().Fog.Mode = mode;
            return GR_OK;
        }
        Genresult __stdcall GetTableMode(unsigned char* table, unsigned int* mode) override
        {
            *table = State().Fog.Table;
            *mode = State().Fog.Mode;
            Call("GetTableMode", IntText(*table) + "," + IntText((int)*mode));
            return GR_OK;
        }
        Genresult __stdcall SetPacked(const Fog8* packed) override
        {
            Call("SetPacked", Fog8Text(*packed));
            State().Fog = *packed;
            return GR_OK;
        }
        Genresult __stdcall GetPacked(Fog8* out) override
        {
            *out = State().Fog;
            Call("GetPacked", Fog8Text(*out));
            return GR_OK;
        }
        Genresult __stdcall SetRangeValue(const float* start, const float* end,
                                          const float* density) override
        {
            const float values[3] = {*start, *end, *density};
            Call("SetRangeValue", FloatsText(values, 3));
            State().Fog.Start = *start;
            State().Fog.End = *end;
            State().Fog.Density = *density;
            return GR_OK;
        }
    };

    class ReverbFacet final : public FacetBase<IReverbControl>
    {
    public:
        Genresult __stdcall SetReverb(unsigned int environment, float volume, float decay,
                                      float damping) override
        {
            const float values[3] = {volume, decay, damping};
            Call("SetReverb", IntText((int)environment) + "," + FloatsText(values, 3));
            State().Reverb = {environment, volume, decay, damping};
            return GR_OK;
        }
        Genresult __stdcall GetReverb(unsigned int* environment, float* volume, float* decay,
                                      float* damping) override
        {
            *environment = State().Reverb.Environment;
            *volume = State().Reverb.Volume;
            *decay = State().Reverb.Decay;
            *damping = State().Reverb.Damping;
            const float values[3] = {*volume, *decay, *damping};
            Call("GetReverb", IntText((int)*environment) + "," + FloatsText(values, 3));
            return GR_OK;
        }
    };

    class PsysFacet final : public FacetBase<IPSysControl>
    {
    public:
        Genresult __stdcall Start() override
        {
            Call("Start");
            return GR_OK;
        }
        Genresult __stdcall StopEffect() override
        {
            Call("StopEffect");
            return GR_OK;
        }
        Genresult __stdcall Tick(int dt) override
        {
            Call("Tick", IntText(dt));
            return GR_OK;
        }
        Genresult __stdcall SetSparam(float value) override
        {
            Call("SetSparam", FloatText(value));
            State().Sparam = value;
            return GR_OK;
        }
        Genresult __stdcall GetSparam(float* out) override
        {
            *out = State().Sparam;
            Call("GetSparam", FloatText(*out));
            return GR_OK;
        }
    };

    class SoundFacet final : public FacetBase<ISoundControl>
    {
    public:
        Genresult __stdcall StartSound(void* desc, int timeMs) override
        {
            Call("StartSound", EventDescText(static_cast<EventDesc*>(desc)) + " time=" + IntText(timeMs));
            return GR_OK;
        }
        Genresult __stdcall StopSound(void* desc) override
        {
            Call("StopSound", EventDescText(static_cast<EventDesc*>(desc)));
            return GR_OK;
        }
        Genresult __stdcall SetAttenuation(float value) override
        {
            Call("SetAttenuation", FloatText(value));
            State().Attenuation = value;
            return GR_OK;
        }
        Genresult __stdcall SetPan(float value) override
        {
            Call("SetPan", FloatText(value));
            State().Pan = value;
            return GR_OK;
        }
        Genresult __stdcall GetAttenuation(float* out) override
        {
            *out = State().Attenuation;
            Call("GetAttenuation", FloatText(*out));
            return GR_OK;
        }
        Genresult __stdcall GetPan(float* out) override
        {
            *out = State().Pan;
            Call("GetPan", FloatText(*out));
            return GR_OK;
        }
        // The stub stores and hands out the slots the mask names (-1: all eight).
        Genresult __stdcall SetAudioProps(const Audio8* props, int mask) override
        {
            Call("SetAudioProps", Audio8Text(*props) + " mask=" + HexText((unsigned)mask));
            CopyMaskedAudio(&State().Audio, *props, mask);
            return GR_OK;
        }
        Genresult __stdcall GetAudioProps(Audio8* props, int mask) override
        {
            CopyMaskedAudio(props, State().Audio, mask);
            Call("GetAudioProps", "mask=" + HexText((unsigned)mask) + " " + Audio8Text(State().Audio));
            return GR_OK;
        }
    };

    class SubtitleFacet final : public FacetBase<ISubtitleControl>
    {
    public:
        Genresult __stdcall ShowSubtitle(int id) override
        {
            Call("ShowSubtitle", IntText(id));
            return GR_OK;
        }
        Genresult __stdcall HideSubtitle(int id) override
        {
            Call("HideSubtitle", IntText(id));
            return GR_OK;
        }
        Genresult __stdcall Slot5() override { return Unused("Slot5"); }
        Genresult __stdcall Slot6() override { return Unused("Slot6"); }
        Genresult __stdcall Slot7(void*) override { return Unused("Slot7"); }
        Genresult __stdcall Slot8(void*) override { return Unused("Slot8"); }
        Genresult __stdcall Slot9(void*) override { return Unused("Slot9"); }
        Genresult __stdcall Slot10(void*) override { return Unused("Slot10"); }
        Genresult __stdcall Slot11(void*) override { return Unused("Slot11"); }
        Genresult __stdcall Slot12(void*) override { return Unused("Slot12"); }
        Genresult __stdcall Slot13(void*) override { return Unused("Slot13"); }
        Genresult __stdcall Slot14(void*) override { return Unused("Slot14"); }
        Genresult __stdcall Slot15(void*) override { return Unused("Slot15"); }

    private:
        Genresult Unused(const char* name)
        {
            Call(name);
            return GR_GENERIC;
        }
    };

    class UserEventFacet final : public FacetBase<IUserEventControl>
    {
    public:
        Genresult __stdcall StartUserEvent(void* desc) override
        {
            Call("StartUserEvent", EventDescText(static_cast<EventDesc*>(desc)));
            return GR_OK;
        }
        Genresult __stdcall StopUserEvent(void* desc) override
        {
            Call("StopUserEvent", EventDescText(static_cast<EventDesc*>(desc)));
            return GR_OK;
        }
        Genresult __stdcall Slot5() override { return Unused("Slot5"); }
        Genresult __stdcall Slot6() override { return Unused("Slot6"); }
        Genresult __stdcall Slot7(void*) override { return Unused("Slot7"); }
        Genresult __stdcall Slot8(void*) override { return Unused("Slot8"); }
        Genresult __stdcall Slot9(void*) override { return Unused("Slot9"); }
        Genresult __stdcall Slot10(void*) override { return Unused("Slot10"); }
        Genresult __stdcall Slot11(void*) override { return Unused("Slot11"); }
        Genresult __stdcall Slot12(void*) override { return Unused("Slot12"); }
        Genresult __stdcall Slot13(void*) override { return Unused("Slot13"); }
        Genresult __stdcall Slot14(void*) override { return Unused("Slot14"); }
        Genresult __stdcall Slot15(void*) override { return Unused("Slot15"); }

    private:
        Genresult Unused(const char* name)
        {
            Call(name);
            return GR_GENERIC;
        }
    };

    // The object attached to one entity. Its facets answer the interfaces of the profile; the
    // reference count is shared and logged.
    class StubEntity
    {
    public:
        StubEntity(int index, const EntitySnap* snap) : m_Index(index)
        {
            InitState(snap);
            m_Geo.Owner = this;
            m_Camera.Owner = this;
            m_Script.Owner = this;
            m_Compound.Owner = this;
            m_Ik.Owner = this;
            m_Light.Owner = this;
            m_D3dLight.Owner = this;
            m_Fog.Owner = this;
            m_Reverb.Owner = this;
            m_Psys.Owner = this;
            m_Sound.Owner = this;
            m_Subtitle.Owner = this;
            m_UserEvent.Owner = this;
            m_Geo.Kind = FACET_GEO;
            m_Camera.Kind = FACET_CAMERA;
            m_Script.Kind = FACET_SCRIPT;
            m_Compound.Kind = FACET_COMPOUND;
            m_Ik.Kind = FACET_IK;
            m_Light.Kind = FACET_LIGHT;
            m_D3dLight.Kind = FACET_D3D_LIGHT;
            m_Fog.Kind = FACET_FOG;
            m_Reverb.Kind = FACET_REVERB;
            m_Psys.Kind = FACET_PSYS;
            m_Sound.Kind = FACET_SOUND;
            m_Subtitle.Kind = FACET_SUBTITLE;
            m_UserEvent.Kind = FACET_USER_EVENT;
        }

        int Index() const { return m_Index; }
        StubState& State() { return m_State; }
        unsigned long References() const { return m_References; }

        // The object handed to AttachEntity. freelancer.exe passes its ICompoundControl
        // facet; any facet will do, since Thorn only queries it.
        IDAComponent* AttachObject() { return &m_Compound; }

        void Call(Facet facet, const char* method, const std::string& args)
        {
            if (args.empty())
                g_Log.Line("c e%d %s.%s", m_Index, FACET_NAMES[facet], method);
            else
                g_Log.Line("c e%d %s.%s %s", m_Index, FACET_NAMES[facet], method, args.c_str());
        }

        Genresult Query(Facet from, const char* iid, void** out)
        {
            for (int facet = 0; facet < FACET_COUNT; ++facet)
            {
                if (std::strcmp(iid, FACET_IIDS[facet]) != 0)
                    continue;
                if (!ProfileAnswers((Facet)facet))
                    break;
                *out = FacetPointer((Facet)facet);
                ++m_References;
                g_Log.Line("c e%d %s.QueryInterface %s ok refs=%lu", m_Index, FACET_NAMES[from],
                           iid, m_References);
                return GR_OK;
            }
            *out = nullptr;
            g_Log.Line("c e%d %s.QueryInterface %s no", m_Index, FACET_NAMES[from], iid);
            return GR_INTERFACE_UNSUPPORTED;
        }

        unsigned long AddRef(Facet from)
        {
            ++m_References;
            g_Log.Line("c e%d %s.AddRef refs=%lu", m_Index, FACET_NAMES[from], m_References);
            return m_References;
        }

        unsigned long Release(Facet from)
        {
            --m_References;
            g_Log.Line("c e%d %s.Release refs=%lu", m_Index, FACET_NAMES[from], m_References);
            return m_References;
        }

    private:
        void* FacetPointer(Facet facet)
        {
            switch (facet)
            {
            case FACET_GEO: return static_cast<IGeoTransformControl*>(&m_Geo);
            case FACET_CAMERA: return static_cast<ICameraControl*>(&m_Camera);
            case FACET_SCRIPT: return static_cast<IScriptControl*>(&m_Script);
            case FACET_COMPOUND: return static_cast<ICompoundControl*>(&m_Compound);
            case FACET_IK: return static_cast<IIKControl*>(&m_Ik);
            case FACET_LIGHT: return static_cast<ILightControl*>(&m_Light);
            case FACET_D3D_LIGHT: return static_cast<ID3DLightControl*>(&m_D3dLight);
            case FACET_FOG: return static_cast<IFogControl*>(&m_Fog);
            case FACET_REVERB: return static_cast<IReverbControl*>(&m_Reverb);
            case FACET_PSYS: return static_cast<IPSysControl*>(&m_Psys);
            case FACET_SOUND: return static_cast<ISoundControl*>(&m_Sound);
            case FACET_SUBTITLE: return static_cast<ISubtitleControl*>(&m_Subtitle);
            case FACET_USER_EVENT: return static_cast<IUserEventControl*>(&m_UserEvent);
            default: return nullptr;
            }
        }

        // The stub starts from the entity's record, as freelancer.exe's objects start from
        // the values GFScript::Spawn gives them.
        void InitState(const EntitySnap* snap)
        {
            m_State.Position = snap->Pos;
            m_State.Orientation = snap->Orient;
            switch (snap->Type)
            {
            case ENTITY_COMPOUND:
            case ENTITY_DEFORMABLE:
                m_State.FloorHeight = snap->FloorHeight;
                break;
            case ENTITY_CAMERA:
            case ENTITY_MONITOR:
                m_State.Camera[0] = snap->Camera.Fovh;
                m_State.Camera[1] = snap->Camera.Aspect;
                m_State.Camera[2] = snap->Camera.NearPlane;
                m_State.Camera[3] = snap->Camera.FarPlane;
                break;
            case ENTITY_LIGHT:
                std::memcpy(m_State.LightColor, snap->Light.Color, sizeof(m_State.LightColor));
                m_State.LightDirection = snap->Light.Direction;
                m_State.LightRange = snap->Light.ScriptRange;
                m_State.LightCutoff = snap->Light.ScriptCutoff;
                m_State.LightOn = snap->Light.On;
                m_State.LightInfinite = snap->Light.Infinite;
                m_State.D3d = snap->Light.D3d;
                m_State.D3dOn = snap->Light.On;
                m_State.D3dDirection = snap->Light.Direction;
                break;
            case ENTITY_SOUND:
                m_State.Audio = snap->Audio;
                m_State.Attenuation = snap->Audio.Attenuation;
                m_State.Pan = snap->Audio.Pan;
                break;
            case ENTITY_PSYS:
                m_State.Sparam = snap->PsysSparam;
                break;
            case ENTITY_SCENE:
            case ENTITY_SUB_SCENE:
                std::memcpy(m_State.LightColor, snap->Scene.Ambient, sizeof(m_State.LightColor));
                m_State.Fog = snap->Scene.Fog;
                break;
            default:
                break;
            }
        }

    public:
        GeoFacet m_Geo;
        CameraFacet m_Camera;
        ScriptFacet m_Script;
        CompoundFacet m_Compound;
        IkFacet m_Ik;
        LightFacet m_Light;
        D3dLightFacet m_D3dLight;
        FogFacet m_Fog;
        ReverbFacet m_Reverb;
        PsysFacet m_Psys;
        SoundFacet m_Sound;
        SubtitleFacet m_Subtitle;
        UserEventFacet m_UserEvent;

    private:
        int m_Index;
        unsigned long m_References = 1;
        StubState m_State;
    };

    template<typename Interface>
    Genresult __stdcall FacetBase<Interface>::QueryInterface(const char* iid, void** out)
    {
        return Owner->Query(Kind, iid, out);
    }

    template<typename Interface>
    unsigned long __stdcall FacetBase<Interface>::AddRef()
    {
        return Owner->AddRef(Kind);
    }

    template<typename Interface>
    unsigned long __stdcall FacetBase<Interface>::Release()
    {
        return Owner->Release(Kind);
    }

    template<typename Interface>
    void FacetBase<Interface>::Call(const char* method, const std::string& args)
    {
        Owner->Call(Kind, method, args);
    }

    template<typename Interface>
    StubState& FacetBase<Interface>::State()
    {
        return Owner->State();
    }

    Genresult __stdcall CompoundFacet::GetHardpointXform(int targetType, const char* name,
                                                        Transform* out)
    {
        StubHardpointXform(Owner->Index(), targetType, name, out);
        Call("GetHardpointXform", IntText(targetType) + "," + QuotedText(name) + " -> " +
                                      TransformText(out));
        return GR_OK;
    }

    // The COM context of the extended profile: it keeps each USER_EVENT's string under the
    // event's id.
    class StubComContext final : public IThornComContext
    {
    public:
        Genresult __stdcall QueryInterface(const char* iid, void** out) override
        {
            g_Log.Line("c com.QueryInterface %s no", iid);
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override
        {
            ++m_References;
            g_Log.Line("c com.AddRef refs=%lu", m_References);
            return m_References;
        }
        unsigned long __stdcall Release() override
        {
            --m_References;
            g_Log.Line("c com.Release refs=%lu", m_References);
            return m_References;
        }
        Genresult __stdcall SetUserEventString(UserEventDesc* desc, const char* text) override
        {
            g_Log.Line("c com.SetUserEventString %s %s", EventDescText(desc).c_str(),
                       QuotedText(text).c_str());
            m_Strings[desc->UniqueID] = text != nullptr ? text : "";
            return GR_OK;
        }
        Genresult __stdcall GetUserEventString(UserEventDesc* desc, char* buffer,
                                               unsigned int size) override
        {
            const std::string& text = m_Strings[desc->UniqueID];
            g_Log.Line("c com.GetUserEventString id=%d size=%u", desc->UniqueID, size);
            if (size == 0)
                return GR_GENERIC;
            const size_t count = std::min<size_t>(text.size(), size);
            std::memcpy(buffer, text.data(), count);
            buffer[count < size ? count : size] = '\0';
            return GR_OK;
        }
        unsigned int __stdcall GetUserEventStringLength(UserEventDesc* desc) override
        {
            const unsigned int length = (unsigned int)m_Strings[desc->UniqueID].size();
            g_Log.Line("c com.GetUserEventStringLength id=%d -> %u", desc->UniqueID, length);
            return length;
        }

    private:
        unsigned long m_References = 1;
        std::map<int, std::string> m_Strings;
    };

    // ------------------------------------------------------------------------------------
    // The run
    // ------------------------------------------------------------------------------------

    struct Options
    {
        std::string BinFolder;
        std::string DataFolder;
        std::string OutPath;
        std::string Scene;
    };

    std::vector<std::unique_ptr<StubEntity>> g_Stubs;
    std::vector<int> g_Handles;

    void LogEntities(const char* when)
    {
        const unsigned long count = g_Engine->GetEntityCount();
        g_Log.Line("entities %s count=%lu", when, count);
        for (unsigned long order = 0; order < count; ++order)
        {
            const int handle = g_Engine->GetEntityHandle((int)order);
            const EntitySnap* snap = g_Engine->GetEntityDesc(handle);
            const EntitySnap* inOrder = g_Engine->GetEntityDescInOrder((int)order);
            g_Log.Line("entity %lu handle=%d same_in_order=%d %s", order, handle,
                       snap == inOrder ? 1 : 0, EntitySnapText(snap).c_str());
            const unsigned long props = g_Engine->GetUserPropCount(handle);
            for (unsigned long n = 0; n < props; ++n)
            {
                const char* key = g_Engine->GetUserPropKey(handle, (int)n);
                char* value = nullptr;
                const Genresult result = g_Engine->GetUserProp(handle, key, &value);
                g_Log.Line("  userprop %s = %s (%d)", QuotedText(key).c_str(),
                           QuotedText(value).c_str(), (int)result);
            }
        }
        FlushFdump();
    }

    void LogEvents(const char* when)
    {
        const unsigned long count = g_Engine->GetEventCount();
        g_Log.Line("events %s count=%lu", when, count);
        for (unsigned long index = 0; index < count; ++index)
        {
            const EventDesc* desc = g_Engine->GetEventByIndex((int)index);
            const EventDesc* byID = desc != nullptr ? g_Engine->GetEventByID(desc->UniqueID) : nullptr;
            g_Log.Line("event %lu same_by_id=%d %s", index, desc == byID ? 1 : 0,
                       EventDescText(desc).c_str());
        }
        FlushFdump();
    }

    void LogPoses(const char* when)
    {
        g_Log.Line("poses %s", when);
        for (int handle : g_Handles)
        {
            Vector position = {};
            Matrix orientation = {};
            const Genresult positionResult = g_Engine->GetEntityPosition(handle, &position);
            const Genresult orientResult = g_Engine->GetEntityOrientation(handle, &orientation);
            g_Log.Line("pose e%d %d %s %d %s", handle, (int)positionResult,
                       VectorText(&position).c_str(), (int)orientResult,
                       MatrixText(&orientation).c_str());
        }
        FlushFdump();
    }

    void Tick(const char* phase, int dt)
    {
        const Genresult result = g_Engine->TickPlayback(dt);
        FlushFdump();
        g_Log.Line("t %s %d r=%d clock=%d state=%d fpu=%x", phase, dt, (int)result,
                   g_Engine->GetClockMs(), (int)g_Engine->GetPlayState(), FpuControl());
    }

    void Control(const char* what, Genresult result)
    {
        FlushFdump();
        g_Log.Line("s %s r=%d clock=%d state=%d", what, (int)result, g_Engine->GetClockMs(),
                   (int)g_Engine->GetPlayState());
    }

    // The frame step of the schedule (about 60 frames per second).
    const int FRAME_MS = 16;
    // Scenes up to this length are played frame by frame from start to end. Longer scenes (the
    // looping base ambience scenes, up to 3,000 s) are played frame by frame for LONG_DENSE_MS,
    // then in LONG_COARSE_TICKS equal steps.
    const int DENSE_SCENE_LIMIT_MS = 300000;
    const int LONG_DENSE_MS = 30000;
    const int LONG_COARSE_TICKS = 250;
    // Ticks after which a clock that does not move ends a loop (a finished scene).
    const int STUCK_TICKS = 3;

    // Ticks of `step` until the clock reaches `until` or stops moving.
    void TickUntil(const char* phase, int until, int step)
    {
        int stuck = 0;
        while (g_Engine->GetClockMs() < until && stuck < STUCK_TICKS)
        {
            const int before = g_Engine->GetClockMs();
            Tick(phase, step);
            stuck = g_Engine->GetClockMs() == before ? stuck + 1 : 0;
        }
    }

    // `count` ticks of one frame.
    void Frames(const char* phase, int count)
    {
        for (int index = 0; index < count; ++index)
            Tick(phase, FRAME_MS);
    }

    void Play()
    {
        const int duration = g_Engine->GetScriptDuration();
        const int end = duration + 1000;
        const int denseEnd = duration <= DENSE_SCENE_LIMIT_MS ? end : LONG_DENSE_MS;
        const int coarseStep = std::max(FRAME_MS, (end - denseEnd) / LONG_COARSE_TICKS + 1);
        g_Log.Line("duration %d dense_until %d coarse_step %d", duration, denseEnd, coarseStep);

        // Phase "play": as GFScript::Start and Update run a scene, without looping: frame by
        // frame to the end and one second more.
        Control("SetLooping(0)", g_Engine->SetLooping(false));
        Control("StartPlayback(0)", g_Engine->StartPlayback(0));
        Tick("play", 0);
        TickUntil("play", denseEnd, FRAME_MS);
        TickUntil("play", end, coarseStep);
        LogPoses("after play");

        // Phase "seek": a restart, a jump to the middle, a pause, a backward step, a few
        // frames and the rest of the scene in two steps.
        Control("StopPlayback", g_Engine->StopPlayback());
        Control("StartPlayback(0)", g_Engine->StartPlayback(0));
        Tick("seek", duration / 2);
        Control("PausePlayback", g_Engine->PausePlayback());
        Tick("seek-paused", FRAME_MS);
        Tick("seek-paused", FRAME_MS);
        Control("StartPlayback(5)", g_Engine->StartPlayback(5));
        Tick("seek-back", -(duration / 4) - 7);
        Frames("seek", 30);
        Tick("seek", duration / 2);
        Tick("seek", duration);

        // Phase "jump": the scene in three large steps.
        Control("StopPlayback", g_Engine->StopPlayback());
        // The label keeps the name of the removed alias slot, so the reference hashes stay valid.
        Control("Slot25Start(0)", g_Engine->StartPlayback(0));
        Tick("jump", duration / 3);
        Tick("jump", duration / 3 + 1);
        Tick("jump", duration);

        // Phase "loop": looped playback. Frames across the end of the scene, one tick that
        // crosses the end in one step, and frames after the second wrap.
        Control("StopPlayback", g_Engine->StopPlayback());
        Control("SetLooping(1)", g_Engine->SetLooping(true));
        Control("StartPlayback(0)", g_Engine->StartPlayback(0));
        Tick("loop", std::max(0, duration - 10 * FRAME_MS));
        Frames("loop", 20);
        Tick("loop-cross", duration / 2 + 37);
        Tick("loop-cross", duration / 2 + 37);
        Frames("loop", 20);
        Control("StopPlayback", g_Engine->StopPlayback());
        Control("SetLooping(0)", g_Engine->SetLooping(false));
        LogPoses("after loop");
    }

    // Save writes through the memory file system; the text goes into the log.
    void SaveScene()
    {
        MemoryFileSystem saveFile("save.thn", std::string());
        const Genresult result = g_Engine->Save(&saveFile);
        FlushFdump();
        const std::string& text = saveFile.Content();
        g_Log.Line("save r=%d writes=%d bytes=%u", (int)result, saveFile.WriteCalls(),
                   (unsigned)text.size());
        for (const std::string& method : saveFile.Unexpected())
            g_Log.Line("save fs.%s", method.c_str());
        // The text line by line, each prefixed, so that a difference shows as one line.
        size_t start = 0;
        while (start < text.size())
        {
            size_t end = text.find('\n', start);
            if (end == std::string::npos)
                end = text.size();
            std::string line = text.substr(start, end - start);
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            g_Log.Line("| %s", QuotedText(line.c_str()).c_str());
            start = end + 1;
        }
    }

    int RunScene(const Options& options, ICOManager* manager)
    {
        std::string content;
        const std::string path = options.DataFolder + "\\" + options.Scene;
        if (!ReadWholeFile(path, &content))
        {
            g_Log.Line("error cannot read %s", options.Scene.c_str());
            return 2;
        }
        g_Log.Line("scene %s bytes=%u profile=%s fpu=%x", options.Scene.c_str(),
                   (unsigned)content.size(), g_Profile == PROFILE_CLIENT ? "client" : "extended",
                   FpuControl());

        IDAComponent* component = CreateComponent(manager, "IScriptEngine");
        if (component == nullptr)
        {
            g_Log.Line("error cannot create IScriptEngine");
            return 2;
        }
        component->QueryInterface(IID_IScriptEngine, reinterpret_cast<void**>(&g_Engine));
        component->Release();
        if (g_Engine == nullptr)
        {
            g_Log.Line("error no IScriptEngine");
            return 2;
        }

        StubComContext comContext;
        if (g_Profile == PROFILE_EXTENDED)
            Control("SetComContext", g_Engine->SetComContext(&comContext));

        MemoryFileSystem sceneFile(options.Scene, content);
        const Genresult loadResult = g_Engine->Load(&sceneFile);
        Control("Load", loadResult);
        for (const std::string& method : sceneFile.Unexpected())
            g_Log.Line("load fs.%s", method.c_str());

        LogEntities("loaded");
        LogEvents("loaded");

        const unsigned long count = g_Engine->GetEntityCount();
        for (unsigned long order = 0; order < count; ++order)
        {
            const int handle = g_Engine->GetEntityHandle((int)order);
            g_Handles.push_back(handle);
            const EntitySnap* snap = g_Engine->GetEntityDesc(handle);
            if (snap == nullptr || !ProfileAttaches(snap->Type))
                continue;
            g_Stubs.push_back(std::make_unique<StubEntity>(handle, snap));
            g_Log.Line("attach e%d type=%d", handle, snap->Type);
            const Genresult result = g_Engine->AttachEntity(handle, g_Stubs.back()->AttachObject());
            Control("AttachEntity", result);
        }
        LogEntities("attached");
        LogPoses("attached");

        Play();

        LogEntities("played");
        LogEvents("played");
        SaveScene();

        for (const std::unique_ptr<StubEntity>& stub : g_Stubs)
        {
            g_Log.Line("detach e%d", stub->Index());
            Control("DetachEntity", g_Engine->DetachEntity(stub->Index()));
        }
        g_Log.Line("release engine");
        g_Engine->Release();
        g_Engine = nullptr;
        FlushFdump();
        for (const std::unique_ptr<StubEntity>& stub : g_Stubs)
            g_Log.Line("stub e%d refs=%lu", stub->Index(), stub->References());
        g_Log.Line("end fpu=%x", FpuControl());
        return 0;
    }

    int RunSceneGuarded(const Options& options, ICOManager* manager)
    {
        __try
        {
            return RunScene(options, manager);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            FlushFdump();
            g_Log.Line("fault 0x%08lx", GetExceptionCode());
            return 3;
        }
    }

    bool ParseOptions(int argc, char** argv, Options* options)
    {
        for (int index = 1; index < argc; ++index)
        {
            const std::string arg = argv[index];
            const bool hasValue = index + 1 < argc;
            if (arg == "--bin" && hasValue)
                options->BinFolder = argv[++index];
            else if (arg == "--data" && hasValue)
                options->DataFolder = argv[++index];
            else if (arg == "--out" && hasValue)
                options->OutPath = argv[++index];
            else if (arg == "--profile" && hasValue)
            {
                const std::string profile = argv[++index];
                if (profile == "client")
                    g_Profile = PROFILE_CLIENT;
                else if (profile == "extended")
                    g_Profile = PROFILE_EXTENDED;
                else
                    return false;
            }
            else if (!arg.empty() && arg[0] != '-' && options->Scene.empty())
                options->Scene = arg;
            else
                return false;
        }
        return !options->BinFolder.empty() && !options->DataFolder.empty() &&
               !options->Scene.empty();
    }
} // namespace

int main(int argc, char** argv)
{
    // No error dialogs: a fault ends the run with an exit code.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    Options options;
    if (!ParseOptions(argc, argv, &options))
    {
        std::fprintf(stderr, "usage: thorn_replay --bin <folder> --data <DATA folder> "
                             "--profile client|extended [--out <log>] <scene>\n");
        return 64;
    }
    if (!options.OutPath.empty() && !g_Log.Open(options.OutPath.c_str()))
    {
        std::fprintf(stderr, "cannot write %s\n", options.OutPath.c_str());
        return 65;
    }
    SetFpuMode(FPU_CLIENT);
    std::string error;
    ICOManager* manager = StartDacom(options.BinFolder, {"x86math.dll", "Thorn.dll"}, &error);
    if (manager == nullptr)
    {
        g_Log.Line("error %s", error.c_str());
        std::printf("hash %s lines %llu bytes %llu\n", g_Log.Digest().c_str(), g_Log.LineCount(),
                    g_Log.ByteCount());
        g_Log.Close();
        return 2;
    }
    // DLL start-up may change the floating-point state; the test sets it again.
    SetFpuMode(FPU_CLIENT);
    FdumpCapture() = true;
    const int result = RunSceneGuarded(options, manager);
    FdumpCapture() = false;
    std::printf("hash %s lines %llu bytes %llu\n", g_Log.Digest().c_str(), g_Log.LineCount(),
                g_Log.ByteCount());
    std::fflush(stdout);
    g_Log.Close();
    // Skip DACOM's unload at exit: a fault there would only hide the result.
    TerminateProcess(GetCurrentProcess(), (UINT)result);
    return result;
}
