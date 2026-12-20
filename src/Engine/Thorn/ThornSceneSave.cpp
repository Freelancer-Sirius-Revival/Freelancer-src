// Saving of a Thorn scene: ThornScene::SaveToFileSystem writes the script as .thn text, with
// the text builder, the entity and event type name tables and the writers of one entity and
// one event record.
//
// The scene class is declared in ThornScene.h and implemented in ThornScene.cpp.
//
// Retail: Thorn.dll, Src\THORN\LuaScriptParser.cpp.

#include "ThornScene.h"
#include "ReadFile/ReadFile.h"

#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

#include "ThornSceneInternal.h"

// Constants local to this file.
namespace
{
    constexpr int NO_CURVE_KEY = -1;
    constexpr unsigned int ALL_LIGHT_PROPS = 0xffffffffu;
} // namespace

// Types and helpers local to this file.
namespace
{
    // The keywords of the save format; the loader reads the same spellings.
    const char* const ENTITY_TYPE_NAMES[] = {
        "UNKNOWN_ENTITY", "COMPOUND",    "DEFORMABLE", "CAMERA",     "MONITOR",
        "LIGHT",          "SOUND",       "MARKER",     "HARDPOINT",  "SCENE",
        "SUB_SCENE",      "MOTION_PATH", "DELETED",    "PSYS"};
    const char* const AXIS_NAMES[] = {"X_AXIS",     "Y_AXIS",     "Z_AXIS",
                                      "NEG_X_AXIS", "NEG_Y_AXIS", "NEG_Z_AXIS"};

    // The light writer's degrees per radian, one float step below RADIANS_TO_DEGREES_FLOAT.
    const float LIGHT_DEGREES_PER_RADIAN = 57.2957763671875f;

    const char* EntityTypeName(int type)
    {
        if (type < 0 || type > THORN_ENTITY_PSYS)
            return ENTITY_TYPE_NAMES[0];
        return ENTITY_TYPE_NAMES[type];
    }

    const char* EventTypeName(int type)
    {
        switch (type)
        {
        case THORN_TYPE_START_MOTION: return "START_MOTION";
        case THORN_TYPE_START_SOUND: return "START_SOUND";
        case THORN_TYPE_START_IK: return "START_IK";
        case THORN_TYPE_PATH_ANIM: return "START_PATH_ANIMATION";
        case THORN_TYPE_ATTACH_ENTITY: return "ATTACH_ENTITY";
        case THORN_TYPE_LIGHT_PROP_ANIM: return "START_LIGHT_PROP_ANIM";
        case THORN_TYPE_CAMERA_PROP_ANIM: return "START_CAMERA_PROP_ANIM";
        case THORN_TYPE_SPATIAL_PROP_ANIM: return "START_SPATIAL_PROP_ANIM";
        case THORN_TYPE_SET_CAMERA: return "SET_CAMERA";
        case THORN_TYPE_CONNECT_HARDPOINTS: return "CONNECT_HARDPOINTS";
        case THORN_TYPE_START_SUB_SCENE: return "START_SUB_SCENE";
        case THORN_TYPE_USER_EVENT: return "USER_EVENT";
        case THORN_TYPE_START_PSYS: return "START_PSYS";
        case THORN_TYPE_PSYS_PROP_ANIM: return "START_PSYS_PROP_ANIM";
        case THORN_TYPE_AUDIO_PROP_ANIM: return "START_AUDIO_PROP_ANIM";
        case THORN_TYPE_FOG_PROP_ANIM: return "START_FOG_PROP_ANIM";
        case THORN_TYPE_REVERB_PROP_ANIM: return "START_REVERB_PROP_ANIM";
        case THORN_TYPE_FLOOR_HEIGHT_ANIM: return "START_FLR_HEIGHT_ANIM";
        case THORN_TYPE_SUBTITLE: return "SUBTITLE";
        default: return "UNDEFINED_EVENT";
        }
    }

    const char* LightTypeName(int type)
    {
        if (type == THORN_LIGHT_SPOT)
            return "L_SPOT";
        if (type == THORN_LIGHT_DIRECT)
            return "L_DIRECT";
        return "L_POINT";
    }

    const char* FogModeName(unsigned int mode)
    {
        if (mode == THORN_FOG_EXP)
            return "F_EXP";
        if (mode == THORN_FOG_EXP2)
            return "F_EXP2";
        if (mode == THORN_FOG_LINEAR)
            return "F_LINEAR";
        return "F_NONE";
    }

    const char* YesNo(int value)
    {
        return value != 0 ? "Y" : "N";
    }

    const char* TargetTypeText(int type)
    {
        if (type == THORN_TARGET_HARDPOINT)
            return ", target_type = HARDPOINT";
        if (type == THORN_TARGET_PART)
            return ", target_type = PART";
        return ", target_type = ROOT";
    }

    // Zero is skipped; any other value, NaN included, is written.
    bool IsNonzero(float value)
    {
        return !(value >= 0.0f && value <= 0.0f);
    }

    // The saved text. It is built in memory and written to the file in one piece.
    class ThornSaveText
    {
    public:
        void Append(const char* text);
        void Appendf(const char* format, ...);
        // A null string is written as NULL.
        void AppendString(const char* format, const char* value);
        // Milliseconds written as seconds, rounded to a float first.
        void AppendSeconds(const char* format, double milliseconds);
        void AppendVector(const char* format, const float* values);
        void AppendVector(const char* format, const Vector& vector) { AppendVector(format, &vector.x); }
        void AppendColor(const char* format, const int* color);
        void AppendMatrix(const char* format, const Matrix& matrix);
        // One write; a short or failed write is not reported.
        void WriteTo(IFileSystem& fileSystem) const;

    private:
        std::string m_Text;
    };

    // Retail: 0x06f2cda0
    void ThornSaveText::Append(const char* text)
    {
        m_Text += text;
    }

    // Retail: 0x06f2cbb0
    void ThornSaveText::Appendf(const char* format, ...)
    {
        va_list args;
        va_start(args, format);
        va_list measure;
        va_copy(measure, args);
        const int length = _vscprintf(format, measure);
        va_end(measure);
        if (length > 0)
        {
            const size_t start = m_Text.size();
            m_Text.resize(start + (size_t)length + 1);
            std::vsnprintf(&m_Text[start], (size_t)length + 1, format, args);
            m_Text.resize(start + (size_t)length);
        }
        va_end(args);
    }

    // Retail: 0x06f2cc90
    void ThornSaveText::AppendString(const char* format, const char* value)
    {
        Appendf(format, value != nullptr ? value : "NULL");
    }

    void ThornSaveText::AppendSeconds(const char* format, double milliseconds)
    {
        const float seconds = (float)(milliseconds * 0.001);
        Appendf(format, seconds);
    }

    // Retail: 0x06f2d080
    void ThornSaveText::AppendVector(const char* format, const float* values)
    {
        Appendf(format, values[0], values[1], values[2]);
    }

    // Retail: 0x06f2cec0
    void ThornSaveText::AppendColor(const char* format, const int* color)
    {
        Appendf(format, color[0], color[1], color[2]);
    }

    // The nine values in column order; a format with fewer fields prints the first ones.
    // Retail: 0x06f2cf60
    void ThornSaveText::AppendMatrix(const char* format, const Matrix& matrix)
    {
        Appendf(format, matrix.e[0][0], matrix.e[1][0], matrix.e[2][0], matrix.e[0][1],
                matrix.e[1][1], matrix.e[2][1], matrix.e[0][2], matrix.e[1][2], matrix.e[2][2]);
    }

    // Retail: 0x06f2ca80
    void ThornSaveText::WriteTo(IFileSystem& fileSystem) const
    {
        unsigned long written = 0;
        fileSystem.Write(0, m_Text.data(), (unsigned long)m_Text.size(), &written, nullptr);
    }

    // The names of a flags field, separated by " +". Each name is written when its bit is set.
    class FlagList
    {
    public:
        FlagList(ThornSaveText& text, unsigned int flags)
            : m_Text(text), m_Flags(flags), m_Known(0), m_Started(false)
        {
        }

        // Retail: 0x06f2cb00
        void Add(unsigned int bit, const char* name)
        {
            m_Known |= bit;
            if ((m_Flags & bit) == 0)
                return;
            m_Text.Append(m_Started ? " + " : " ");
            m_Text.Append(name);
            m_Started = true;
        }

        bool Started() const { return m_Started; }
        // The set bits that no Add call named.
        unsigned int Unknown() const { return m_Flags & ~m_Known; }

    private:
        ThornSaveText& m_Text;
        unsigned int m_Flags;
        unsigned int m_Known;
        bool m_Started;
    };

    // Copy at most `capacity` bytes, escaping \\ \r \n \b when
    // both bytes fit. Used for strings embedded in the saved Lua text.
    // Retail: 0x06f2c310
    char* EscapeThornString(char* destination, const char* source, int capacity)
    {
        if (source == nullptr)
            return nullptr;
        if (destination == nullptr || capacity <= 0)
            return nullptr;

        char* out = destination;
        int remaining = capacity;
        const char* in = source;
        while (*in != '\0' && remaining > 0)
        {
            char escape = '\0';
            if (*in == '\\')
                escape = '\\';
            else if (*in == '\r')
                escape = 'r';
            else if (*in == '\n')
                escape = 'n';
            else if (*in == '\b')
                escape = 'b';

            if (escape != '\0' && remaining > 2)
            {
                *out++ = '\\';
                *out++ = escape;
                remaining -= 2;
            }
            else
            {
                *out++ = *in;
                --remaining;
            }
            ++in;
        }
        if (remaining != 0)
            *out = '\0';
        else
            *(out - 1) = '\0';
        return destination;
    }

    // Retail: 0x06f2c3e0
    void SaveFogProps(ThornSaveText& text, const ThornFog8& fog, unsigned int mask)
    {
        if ((mask & THORN_FOG_BIT_ON) != 0)
            text.Appendf("fogon = %s, ", YesNo(fog.On));
        if ((mask & THORN_FOG_BIT_TABLE) != 0)
            text.Appendf("fogtable = %s, ", YesNo(fog.Table));
        if ((mask & THORN_FOG_BIT_COLOR) != 0)
            text.AppendColor("fogcolor = {%d, %d, %d}, ", fog.Color);
        if ((mask & THORN_FOG_BIT_MODE) != 0)
            text.Appendf("fogmode = %s, ", FogModeName(fog.Mode));
        if ((mask & THORN_FOG_BIT_START) != 0)
            text.Appendf("fogstart = %.6f, ", fog.Start);
        if ((mask & THORN_FOG_BIT_END) != 0)
            text.Appendf("fogend = %.6f, ", fog.End);
        if ((mask & THORN_FOG_BIT_DENSITY) != 0)
            text.Appendf("fogdensity = %.6f, ", fog.Density);
    }

    // Retail: 0x06f2c8f0
    void SaveReverbProps(ThornSaveText& text, const ThornReverb4& reverb, unsigned int mask)
    {
        if ((mask & THORN_REVERB_BIT_ENVIRONMENT) != 0)
            text.Appendf("env = %d, ", (int)reverb.Environment);
        if ((mask & THORN_REVERB_BIT_VOLUME) != 0)
            text.Appendf("vol = %.6f, ", reverb.Volume);
        if ((mask & THORN_REVERB_BIT_DECAY) != 0)
            text.Appendf("decay = %.6f, ", reverb.Decay);
        if ((mask & THORN_REVERB_BIT_DAMPING) != 0)
            text.Appendf("damping = %.6f, ", reverb.Damping);
    }

    // The cutoff and theta angles, written in degrees.
    void SaveLightAngle(ThornSaveText& text, const char* prefix, const char* key, float radians,
                        const char* suffix)
    {
        const float degrees = radians * LIGHT_DEGREES_PER_RADIAN;
        text.Appendf("%s%s = %.6f, %s", prefix, key, degrees, suffix);
    }

    // Each selected field as prefix, key, value and suffix.
    // Retail: 0x06f2c560
    void SaveLightProps(ThornSaveText& text, const char* prefix, const char* suffix,
                        const ThornLightProps& props, unsigned int mask)
    {
        const D3DLight8& light = props.D3d;
        if ((mask & THORN_LIGHT_BIT_ON) != 0)
            text.Appendf("%son = %s, %s", prefix, YesNo(props.On), suffix);
        if ((mask & THORN_LIGHT_BIT_COLOR) != 0)
        {
            text.Appendf("%scolor = ", prefix);
            text.AppendColor("{%d, %d, %d}, ", props.Color);
            text.Append(suffix);
        }
        if ((mask & THORN_LIGHT_BIT_DIFFUSE) != 0)
        {
            text.Appendf("%sdiffuse = ", prefix);
            text.AppendVector("{ %.6f, %.6f, %.6f }, ", light.Diffuse);
            text.Append(suffix);
        }
        if ((mask & THORN_LIGHT_BIT_SPECULAR) != 0)
        {
            text.Appendf("%sspecular = ", prefix);
            text.AppendVector("{ %.6f, %.6f, %.6f }, ", light.Specular);
            text.Append(suffix);
        }
        if ((mask & THORN_LIGHT_BIT_AMBIENT) != 0)
        {
            text.Appendf("%sambient = ", prefix);
            text.AppendVector("{ %.6f, %.6f, %.6f }, ", light.Ambient);
            text.Append(suffix);
        }
        if ((mask & THORN_LIGHT_BIT_DIRECTION) != 0)
        {
            text.Appendf("%sdirection = ", prefix);
            text.AppendVector("{ %.6f, %.6f, %.6f }, ", props.Direction);
            text.Append(suffix);
        }
        if ((mask & THORN_LIGHT_BIT_RANGE) != 0)
            text.Appendf("%srange = %.6f, %s", prefix, light.Range, suffix);
        if ((mask & THORN_LIGHT_BIT_CUTOFF) != 0)
            SaveLightAngle(text, prefix, "cutoff", light.Phi, suffix);
        if ((mask & THORN_LIGHT_BIT_TYPE) != 0)
            text.Appendf("%stype = %s, %s", prefix, LightTypeName(light.Type), suffix);
        if ((mask & THORN_LIGHT_BIT_THETA) != 0)
            SaveLightAngle(text, prefix, "theta", light.Theta, suffix);
        if ((mask & THORN_LIGHT_BIT_ATTEN) != 0)
        {
            text.Appendf("%satten = ", prefix);
            text.AppendVector("{ %.10f, %.10f, %.10f }, ", light.Attenuation);
            text.Append(suffix);
        }
    }

    // The param_curve table: the curve's class ID and each key as { time, value, tangent in,
    // tangent out }. The head of the table is written with the first key that can be read,
    // so a curve whose keys cannot be read gives only the closing braces. A curve without
    // keys writes nothing.
    // Retail: 0x06f2d120
    void SaveParamCurve(ThornSaveText& text, IParamCurve& curve)
    {
        const unsigned int count = curve.GetKeyCount();
        if (count == 0)
            return;
        const char* classId = curve.GetClassID();
        bool wroteHead = false;
        for (unsigned int index = 0; index < count; ++index)
        {
            const int id = curve.GetKeyID((int)index);
            if (id == NO_CURVE_KEY)
                continue;
            float time;
            float value;
            float tangentIn;
            float tangentOut;
            if (!curve.ReadKey(id, &time, &value, &tangentIn, &tangentOut))
                continue;
            if (!wroteHead)
            {
                text.Appendf(", param_curve = {CLSID = \"%s\", points = {", classId);
                wroteHead = true;
            }
            text.Appendf("{ %.6f, %.6f, %.6f, %.6f },", time, value, tangentIn, tangentOut);
        }
        text.Append("}}");
    }

    // ---------------------------------------------------------------------------------------
    // Entities
    // ---------------------------------------------------------------------------------------

    bool HasSpatialProps(int type)
    {
        switch (type)
        {
        case THORN_ENTITY_COMPOUND:
        case THORN_ENTITY_DEFORMABLE:
        case THORN_ENTITY_CAMERA:
        case THORN_ENTITY_LIGHT:
        case THORN_ENTITY_SOUND:
        case THORN_ENTITY_MARKER:
        case THORN_ENTITY_SCENE:
        case THORN_ENTITY_SUB_SCENE:
        case THORN_ENTITY_MOTION_PATH:
        case THORN_ENTITY_PSYS:
            return true;
        default:
            return false;
        }
    }

    // Name, type, template and the group fields.
    void SaveEntityCommon(ThornSaveText& text, const ThornEntitySnap& entity)
    {
        // entity_name is written raw; only template_name is escaped.
        text.AppendString("\t\tentity_name = \"%s\",\r\n", entity.Name);
        text.Appendf("\t\ttype = %s,\r\n", EntityTypeName(entity.Type));
        char templateName[1024] = "";
        if (entity.TemplateName != nullptr)
            EscapeThornString(templateName, entity.TemplateName, sizeof(templateName));
        text.Appendf("\t\ttemplate_name = \"%s\",\r\n", templateName);
        text.Appendf("\t\tlt_grp = %d, srt_grp = %d, usr_flg = %d", entity.LtGrp,
                     (signed char)entity.SrtGrp, entity.UsrFlg);
    }

    // Set bits that no keyword names are written as one number after the names.
    void SaveEntityFlags(ThornSaveText& text, const ThornEntitySnap& entity)
    {
        if (entity.Flags == 0)
            return;
        text.Append(",\r\n\t\tflags =");
        FlagList list(text, (unsigned int)entity.Flags);
        list.Add(THORN_ENTITY_FLAG_REFERENCE, "REFERENCE");
        list.Add(THORN_ENTITY_FLAG_HIDDEN, "HIDDEN");
        switch (entity.Type)
        {
        case THORN_ENTITY_COMPOUND:
        case THORN_ENTITY_DEFORMABLE:
        case THORN_ENTITY_PSYS:
            list.Add(THORN_ENTITY_FLAG_LIT_DYNAMIC, "LIT_DYNAMIC");
            list.Add(THORN_ENTITY_FLAG_LIT_AMBIENT, "LIT_AMBIENT");
            break;
        case THORN_ENTITY_SOUND:
            list.Add(THORN_ENTITY_FLAG_SOUND_SPATIAL, "SPATIAL");
            list.Add(THORN_ENTITY_FLAG_SOUND_LOOP, "LOOP");
            list.Add(THORN_ENTITY_FLAG_SOUND_STREAM, "STREAM");
            break;
        case THORN_ENTITY_SCENE:
            list.Add(THORN_ENTITY_FLAG_FOG_PROPS_REMOVED, "FOG_PROPS_REMOVED");
            break;
        default:
            break;
        }
        if (list.Unknown() == 0)
            return;
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", __FILE__, __LINE__,
                "Unknown flag value detected on entity\n");
        if (list.Started())
            text.Append("+");
        text.Appendf(" %d", (int)list.Unknown());
    }

    void SaveEntitySpatial(ThornSaveText& text, ThornScene& scene, int index)
    {
        Vector pos;
        Matrix orient;
        scene.GetEntityPos(index, &pos);
        scene.GetEntityOrient(index, &orient);
        text.Append(",\r\n\t\tspatialprops =\r\n\t\t{\r\n");
        text.AppendVector("\t\t\tpos = { %.6f, %.6f, %.6f },\r\n", pos);
        text.AppendMatrix("\t\t\torient = { { %.6f, %.6f, %.6f },{ %.6f, %.6f, %.6f },"
                          "{ %.6f, %.6f, %.6f } }\r\n", orient);
        text.Append("\t\t}");
    }

    void SaveEntityAudio(ThornSaveText& text, const ThornEntitySnap& entity)
    {
        const ThornAudio8& audio = entity.Audio;
        text.Append(",\r\n\t\taudioprops =\r\n\t\t{\r\n");
        text.Appendf("\t\t\tattenuation = %.6f,\r\n", audio.Attenuation);
        text.Appendf("\t\t\tpan = %.6f,\r\n", audio.Pan);
        text.Appendf("\t\t\tdmin = %.6f,\r\n", audio.Dmin);
        text.Appendf("\t\t\tdmax = %.6f,\r\n", audio.Dmax);
        text.Appendf("\t\t\tain = %u,\r\n", (unsigned int)audio.Ain);
        text.Appendf("\t\t\taout = %u,\r\n", (unsigned int)audio.Aout);
        text.Appendf("\t\t\tatout = %.6f,\r\n", audio.Atout);
        text.Appendf("\t\t\trmix = %.6f,\r\n", audio.Rmix);
        text.Append("\t\t}");
    }

    void SaveEntityPath(ThornSaveText& text, const ThornEntitySnap& entity)
    {
        text.Append(",\r\n\t\tpathprops =\r\n\t\t{\r\n");
        text.AppendString("\r\n\t\t\tpath_type = \"%s\"", entity.MotionPath.PathType);
        IPersistString* path = entity.MotionPath.MotionPath;
        if (path != nullptr)
        {
            const unsigned long size = path->EstimateSize();
            if (size != 0)
            {
                std::vector<char> data(size + 1);
                path->Save(data.data(), size);
                text.Appendf(",\r\n\t\t\tpath_data = \"%s\"\r\n", data.data());
            }
        }
        text.Append("\t\t}");
    }

    // The properties block of the entity's type.
    void SaveEntityTypeProps(ThornSaveText& text, const ThornEntitySnap& entity)
    {
        switch (entity.Type)
        {
        case THORN_ENTITY_CAMERA:
            text.Append(",\r\n\t\tcameraprops =\r\n\t\t{\r\n");
            text.Appendf("\t\t\tfovh = %.6f,\r\n", entity.Camera.Fovh);
            text.Appendf("\t\t\thvaspect = %.6f,\r\n", entity.Camera.Aspect);
            text.Appendf("\t\t\tnearplane = %.6f,\r\n", entity.Camera.NearPlane);
            text.Appendf("\t\t\tfarplane = %.6f\r\n", entity.Camera.FarPlane);
            text.Append("\t\t}");
            break;
        case THORN_ENTITY_DEFORMABLE:
            text.Append(",\r\n\t\tcompoundprops =\r\n\t\t{\r\n");
            text.Appendf("\t\t\tfloor_height = %.6f\r\n", entity.FloorHeight);
            text.Append("\t\t}");
            break;
        case THORN_ENTITY_LIGHT:
            text.Append(",\r\n\t\tlightprops =\r\n\t\t{\r\n");
            SaveLightProps(text, "\t\t\t", "\r\n", entity.Light, ALL_LIGHT_PROPS);
            text.Append("\t\t}");
            break;
        case THORN_ENTITY_SOUND:
            SaveEntityAudio(text, entity);
            break;
        case THORN_ENTITY_SCENE:
        case THORN_ENTITY_SUB_SCENE:
            text.Appendf(",\r\n\t\tup = %s", AXIS_NAMES[entity.Scene.UpAxis]);
            text.Appendf(",\r\n\t\tfront = %s", AXIS_NAMES[entity.Scene.FrontAxis]);
            text.Appendf(",\r\n\t\tambient = {%d,%d,%d}", entity.Scene.Ambient[0],
                         entity.Scene.Ambient[1], entity.Scene.Ambient[2]);
            break;
        case THORN_ENTITY_MOTION_PATH:
            SaveEntityPath(text, entity);
            break;
        case THORN_ENTITY_PSYS:
            text.Append(",\r\n\t\tpsysprops =\r\n\t\t{\r\n");
            text.Appendf("\t\t\tsparam = %.6f\r\n", entity.PsysSparam);
            text.Append("\t\t}");
            break;
        default:
            break;
        }
    }

    void SaveEntityUserProps(ThornSaveText& text, ThornScene& scene, int index)
    {
        const unsigned long count = scene.UserPropCount(index);
        if (count == 0)
            return;
        text.Append(",\r\n\t\tuserprops =\r\n\t\t{\r\n");
        for (unsigned long prop = 0; prop < count; ++prop)
        {
            const char* key = scene.UserPropKey(index, (int)prop);
            if (key == nullptr)
                continue;
            char* value = nullptr;
            if (scene.UserProp(index, key, &value) != GR_OK)
                continue;
            text.Appendf("\t\t\t%s = ", key);
            text.AppendString("\"%s\",\r\n", value);
        }
        text.Append("\t\t}");
    }

    // Writes the record of one entity of the entities table, with the separator before it
    // when `separate` is set. Returns false, with nothing written, when the index has no
    // entity.
    bool SaveEntity(ThornSaveText& text, ThornScene& scene, int index, bool separate)
    {
        const ThornEntitySnap* entity = scene.EntitySnap(index);
        if (entity == nullptr)
            return false;
        text.Append(separate ? ",\r\n\r\n\t{\r\n" : "\r\n\t{\r\n");
        SaveEntityCommon(text, *entity);
        SaveEntityFlags(text, *entity);
        if (HasSpatialProps(entity->Type))
            SaveEntitySpatial(text, scene, index);
        SaveEntityTypeProps(text, *entity);
        SaveEntityUserProps(text, scene, index);
        text.Append("\r\n\t}");
        return true;
    }

    // ---------------------------------------------------------------------------------------
    // Events
    // ---------------------------------------------------------------------------------------

    void SaveEventFlags(ThornSaveText& text, const ThornEventDesc& desc)
    {
        if (desc.EventFlags != 0)
            text.Appendf(", event_flags = %d", desc.EventFlags);
    }

    void SaveUseScriptDuration(ThornSaveText& text, const ThornEventDesc& desc)
    {
        if ((desc.Flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
            text.Append(", flags = USE_SCRIPT_DURATION");
    }

    void SaveEventParamCurve(ThornSaveText& text, const ThornEventDesc& desc)
    {
        if (desc.ParamCurve == nullptr)
            return;
        SaveParamCurve(text, *desc.ParamCurve);
        text.Appendf(", pcurve_period = %d", desc.ParamCurvePeriod);
    }

    void SaveTarget(ThornSaveText& text, const char* part, int type)
    {
        if (part != nullptr)
            text.Appendf(", target_part = \"%s\"", part);
        text.Append(TargetTypeText(type));
    }

    // The flags of a path animation or an attachment. Relative and parent flags alone do not
    // open the field.
    void SavePathAttachFlags(ThornSaveText& text, const ThornEventDesc& desc, bool attach)
    {
        const unsigned int opening = THORN_FLAG_USE_SCRIPT_DURATION | THORN_FLAG_POSITION |
                                     THORN_FLAG_ORIENTATION | THORN_FLAG_LOOK_AT;
        if ((desc.Flags & opening) == 0)
            return;
        text.Append(", flags =");
        FlagList list(text, (unsigned int)desc.Flags);
        list.Add(THORN_FLAG_USE_SCRIPT_DURATION, "USE_SCRIPT_DURATION");
        list.Add(THORN_FLAG_POSITION, "POSITION");
        list.Add(THORN_FLAG_ORIENTATION, "ORIENTATION");
        list.Add(THORN_FLAG_LOOK_AT, "LOOK_AT");
        list.Add(THORN_FLAG_ENTITY_RELATIVE, "ENTITY_RELATIVE");
        if (attach)
        {
            list.Add(THORN_FLAG_ORIENT_RELATIVE, "ORIENTATION_RELATIVE");
            list.Add(THORN_FLAG_PARENT_CHILD, "PARENT_CHILD");
        }
    }

    // The user event string comes from the COM context; without one it is left out.
    void SaveUserEvent(ThornSaveText& text, ThornEventDesc& desc, IThornComContext* comContext)
    {
        SaveEventFlags(text, desc);
        if (comContext == nullptr)
            return;
        ThornUserEventDesc& user = static_cast<ThornUserEventDesc&>(desc);
        const unsigned int size = comContext->GetUserEventStringLength(&user);
        if (size == 0)
            return;
        std::vector<char> buffer(size + 1);
        if (comContext->GetUserEventString(&user, buffer.data(), size) == GR_OK)
            text.Appendf(", user_event_string = \"%s\"", buffer.data());
    }

    void SaveSound(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornSoundEventDesc& sound = static_cast<const ThornSoundEventDesc&>(desc);
        if (sound.SoundStartTime != 0)
            text.Appendf(", start_time = %d", sound.SoundStartTime);
        const unsigned int opening = THORN_FLAG_USE_SCRIPT_DURATION | THORN_FLAG_SOUND_SPATIAL |
                                     THORN_FLAG_SOUND_STREAM | THORN_FLAG_SOUND_LOOP;
        if ((desc.Flags & opening) != 0)
        {
            text.Append(", flags =");
            FlagList list(text, (unsigned int)desc.Flags);
            list.Add(THORN_FLAG_USE_SCRIPT_DURATION, "USE_SCRIPT_DURATION");
            list.Add(THORN_FLAG_SOUND_SPATIAL, "SPATIAL");
            list.Add(THORN_FLAG_SOUND_LOOP, "LOOP");
            list.Add(THORN_FLAG_SOUND_STREAM, "STREAM");
        }
        SaveEventFlags(text, desc);
    }

    void SaveLightPropAnim(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornLightEventDesc& light = static_cast<const ThornLightEventDesc&>(desc);
        text.Append(", lightprops = {");
        SaveLightProps(text, "", "", light.Target, (unsigned int)light.Mask);
        text.Append("}");
        SaveUseScriptDuration(text, desc);
        SaveEventParamCurve(text, desc);
    }

    void SaveCameraPropAnim(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornCameraEventDesc& camera = static_cast<const ThornCameraEventDesc&>(desc);
        static const char* const KEYS[] = {"fovh", "aspect", "near", "far"};
        static const int BITS[] = {
            THORN_CAM_BIT_FOVH, THORN_CAM_BIT_ASPECT, THORN_CAM_BIT_NEAR, THORN_CAM_BIT_FAR};
        text.Append(", cameraprops = {");
        bool wroteField = false;
        for (int field = 0; field < 4; ++field)
        {
            if ((camera.Mask & BITS[field]) == 0)
                continue;
            text.Appendf(wroteField ? ", %s = %.6f" : "%s = %.6f", KEYS[field], camera.Target[field]);
            wroteField = true;
        }
        text.Append("}");
        SaveUseScriptDuration(text, desc);
        SaveEventFlags(text, desc);
        SaveEventParamCurve(text, desc);
    }

    void SavePathAnim(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornPathEventDesc& path = static_cast<const ThornPathEventDesc&>(desc);
        text.Appendf(", start_percent = %.6f", path.StartPercent);
        text.Appendf(", stop_percent = %.6f", path.StopPercent);
        text.AppendVector(", offset = { %.6f, %.6f, %.6f }", path.Offset);
        text.Appendf(", up = %s", AXIS_NAMES[path.LookAtUpAxis]);
        text.Appendf(", front = %s", AXIS_NAMES[path.LookAtFrontAxis]);
        SavePathAttachFlags(text, desc, false);
        SaveEventFlags(text, desc);
        SaveEventParamCurve(text, desc);
    }

    // Only a written position puts a comma before the next field, so orient followed by
    // axisrot without pos has none between them.
    void SaveSpatialPropAnim(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornSpatialEventDesc& spatial = static_cast<const ThornSpatialEventDesc&>(desc);
        SaveTarget(text, spatial.TargetPart, spatial.TargetType);
        text.Append(", spatialprops = {");
        const bool wrotePosition = (spatial.Mask & THORN_SPATIAL_BIT_POS) != 0;
        if (wrotePosition)
            text.AppendVector("pos = { %.6f, %.6f, %.6f }", spatial.Position);
        if ((spatial.Mask & THORN_SPATIAL_BIT_ORIENT) != 0)
        {
            if (wrotePosition)
                text.Append(", ");
            if ((desc.Flags & THORN_FLAG_QUAT_ORIENT) != 0)
            {
                // The quaternion is written as the first four values of its matrix.
                Matrix orientation;
                AcquireThornMathEngine()->QuaternionToMatrix(orientation, spatial.Rotation);
                text.AppendMatrix("q_orient = { %.6f, %.6f, %.6f, %.6f }", orientation);
            }
            else
            {
                text.AppendMatrix("orient = { { %.6f, %.6f, %.6f },{ %.6f, %.6f, %.6f },"
                                  "{ %.6f, %.6f, %.6f } }", spatial.Orient);
            }
        }
        if ((spatial.Mask & THORN_SPATIAL_BIT_AXIS_ROT) != 0)
        {
            if (wrotePosition)
                text.Append(", ");
            text.Appendf("axisrot = {%.6f, %s}", spatial.AxisRotAngle, AXIS_NAMES[spatial.AxisRotAxis]);
        }
        text.Append("}");
        SaveUseScriptDuration(text, desc);
        SaveEventFlags(text, desc);
        SaveEventParamCurve(text, desc);
    }

    void SaveAttach(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornAttachEventDesc& attach = static_cast<const ThornAttachEventDesc&>(desc);
        text.AppendVector(", offset = { %.6f, %.6f, %.6f }", attach.Offset);
        text.Appendf(", up = %s", AXIS_NAMES[attach.UpAxis]);
        text.Appendf(", front = %s", AXIS_NAMES[attach.FrontAxis]);
        SaveTarget(text, attach.TargetPart, attach.TargetType);
        SavePathAttachFlags(text, desc, true);
        SaveEventFlags(text, desc);
    }

    void SaveConnect(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornConnectEventDesc& connect = static_cast<const ThornConnectEventDesc&>(desc);
        text.AppendString(", hardpoint = \"%s\"", connect.Hardpoint);
        text.AppendString(", parent_hardpoint = \"%s\"", connect.ParentHardpoint);
        SaveUseScriptDuration(text, desc);
        SaveEventFlags(text, desc);
    }

    // A motion has no duration before its fields; it opens its table with the animation, so
    // without one the table is not opened.
    void SaveMotion(ThornSaveText& text, const ThornEventDesc& desc, const ThornEntitySnap& primary)
    {
        const ThornMotionEventDesc& motion = static_cast<const ThornMotionEventDesc&>(desc);
        if (motion.Animation != nullptr)
            text.Appendf(", {animation = \"%s\"", motion.Animation);
        if (motion.LockedBone != nullptr)
            text.Appendf(", locked_bone = \"%s\"", motion.LockedBone);
        text.AppendSeconds(", duration = %.3f", (double)desc.DurationMs);
        if (IsNonzero(motion.StartTime))
            text.Appendf(", start_time = %.3f", motion.StartTime);
        if (IsNonzero(motion.TransTime))
            text.Appendf(", trans_time = %.3f", motion.TransTime);
        if (IsNonzero(motion.TimeScale))
            text.Appendf(", time_scale = %.6f", motion.TimeScale);
        if (IsNonzero(motion.Weight))
            text.Appendf(", weight = %.6f", motion.Weight);
        if (primary.Type == THORN_ENTITY_DEFORMABLE)
            text.Appendf(", heading = %.6f", motion.Heading);
        else if (IsNonzero(motion.TransScale))
            text.Appendf(", trans_scale = %.6f", motion.TransScale);
        SaveUseScriptDuration(text, desc);
        SaveEventFlags(text, desc);
    }

    void SaveIk(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornStartIkDesc& ik = static_cast<const ThornStartIkDesc&>(desc);
        text.AppendString(", end_effector = \"%s\"", ik.EndEffector);
        text.Appendf(", count_to_root = %d", ik.CountToRoot);
        SaveTarget(text, ik.TargetPart, ik.TargetType);
        text.Appendf(", damping = %.6f", ik.Damping);
        text.Appendf(", up = %s", AXIS_NAMES[ik.LookAtUpAxis]);
        text.Appendf(", front = %s", AXIS_NAMES[ik.LookAtFrontAxis]);
        text.Appendf(", point_at = %d", (int)ik.PointAt);
        text.Appendf(", move_to = %d", (int)ik.MoveTo);
        text.Appendf(", transition_duration = %.3f", ik.TransitionDuration);
        SaveUseScriptDuration(text, desc);
        SaveEventFlags(text, desc);
    }

    // start_time is in milliseconds (the sub-scene's Start takes it as dtMs), written with
    // the general float format so that the loader reads the same value back.
    void SaveSubScene(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornSubSceneEventDesc& subScene = static_cast<const ThornSubSceneEventDesc&>(desc);
        if (IsNonzero(subScene.StartTime))
            text.Appendf(", start_time = %.6f", subScene.StartTime);
        SaveUseScriptDuration(text, desc);
        SaveEventFlags(text, desc);
    }

    void SavePsysPropAnim(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornPsysPropEventDesc& psys = static_cast<const ThornPsysPropEventDesc&>(desc);
        SaveEventFlags(text, desc);
        text.Append(", psysprops = {");
        if ((psys.Mask & THORN_PSYS_BIT_SPARAM) != 0)
            text.Appendf("sparam = %.6f", psys.Sparam);
        text.Append("}");
        SaveEventParamCurve(text, desc);
    }

    // One key of a masked property list when its bit is set in mask, after ", " unless it is the
    // first key written.
    void AppendMaskedFloat(ThornSaveText& text, bool& wroteField, int mask, int bit, const char* key,
                           float value)
    {
        if ((mask & bit) == 0)
            return;
        text.Appendf(wroteField ? ", %s = %.6f" : "%s = %.6f", key, value);
        wroteField = true;
    }

    void AppendMaskedInt(ThornSaveText& text, bool& wroteField, int mask, int bit, const char* key,
                         int value)
    {
        if ((mask & bit) == 0)
            return;
        text.Appendf(wroteField ? ", %s = %d" : "%s = %d", key, value);
        wroteField = true;
    }

    void SaveAudioPropAnim(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornAudioPropEventDesc& audio = static_cast<const ThornAudioPropEventDesc&>(desc);
        const ThornAudio8& target = audio.Target;
        const int mask = audio.Mask;
        text.Append(", audioprops = {");
        bool wroteField = false;
        AppendMaskedFloat(text, wroteField, mask, THORN_AUDIO_BIT_ATTENUATION, "attenuation",
                          target.Attenuation);
        AppendMaskedFloat(text, wroteField, mask, THORN_AUDIO_BIT_PAN, "pan", target.Pan);
        AppendMaskedFloat(text, wroteField, mask, THORN_AUDIO_BIT_DMIN, "dmin", target.Dmin);
        AppendMaskedFloat(text, wroteField, mask, THORN_AUDIO_BIT_DMAX, "dmax", target.Dmax);
        AppendMaskedInt(text, wroteField, mask, THORN_AUDIO_BIT_AIN, "ain", target.Ain);
        AppendMaskedInt(text, wroteField, mask, THORN_AUDIO_BIT_AOUT, "aout", target.Aout);
        AppendMaskedFloat(text, wroteField, mask, THORN_AUDIO_BIT_ATOUT, "atout", target.Atout);
        AppendMaskedFloat(text, wroteField, mask, THORN_AUDIO_BIT_RMIX, "rmix", target.Rmix);
        text.Append("}");
        SaveUseScriptDuration(text, desc);
        SaveEventParamCurve(text, desc);
    }

    void SaveFogPropAnim(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornFogEventDesc& fog = static_cast<const ThornFogEventDesc&>(desc);
        SaveEventFlags(text, desc);
        text.Append(", fogprops = {");
        SaveFogProps(text, fog.Target, (unsigned int)fog.Mask);
        text.Append("}");
        SaveEventParamCurve(text, desc);
    }

    void SaveReverbPropAnim(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornReverbEventDesc& reverb = static_cast<const ThornReverbEventDesc&>(desc);
        SaveEventFlags(text, desc);
        text.Append(", reverbprops = {");
        SaveReverbProps(text, reverb.Target, (unsigned int)reverb.Mask);
        text.Append("}");
        SaveEventParamCurve(text, desc);
    }

    void SaveFloorHeightAnim(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornFloorEventDesc& floor = static_cast<const ThornFloorEventDesc&>(desc);
        SaveTarget(text, floor.TargetPart, floor.TargetType);
        text.Appendf(", floor_height = %.6f", floor.FloorHeight);
        SaveUseScriptDuration(text, desc);
        SaveEventFlags(text, desc);
        SaveEventParamCurve(text, desc);
    }

    void SaveSubtitle(ThornSaveText& text, const ThornEventDesc& desc)
    {
        const ThornSubtitleEventDesc& subtitle = static_cast<const ThornSubtitleEventDesc&>(desc);
        if (subtitle.Strid != 0)
            text.Appendf(", strid = %u", subtitle.Strid);
        SaveEventFlags(text, desc);
    }

    // The start time, type and entity names that open every event record.
    void SaveEventHead(ThornSaveText& text, ThornScene& scene, const ThornEventDesc& desc,
                       const ThornEntitySnap& primary, unsigned int index)
    {
        text.Append(index == 0 ? "\r\n\t" : ",\r\n\t");
        text.AppendSeconds("{%.3f", (double)(unsigned int)desc.StartMs);
        text.Appendf(", %s", EventTypeName(desc.Type));
        text.AppendString(", {\"%s\"", primary.Name);
        const ThornEntitySnap* secondary =
            desc.SecondaryIndex >= 0 ? scene.EntitySnap(desc.SecondaryIndex) : nullptr;
        if (secondary != nullptr)
            text.AppendString(", \"%s\"}", secondary->Name);
        else
            text.Append("}");
    }

    // Writes the record of the event at `index` of the master list in the events table.
    void SaveEvent(ThornSaveText& text, ThornScene& scene, unsigned int index,
                   IThornComContext* comContext)
    {
        ThornEventDesc& desc = *scene.EventDescByIndex((int)index);
        const ThornEntitySnap& primary = *scene.EntitySnap(desc.PrimaryIndex);
        SaveEventHead(text, scene, desc, primary, index);

        const int type = desc.Type;
        if (type == THORN_TYPE_SET_CAMERA || type < THORN_EVENT_TYPE_MIN || type > THORN_EVENT_TYPE_MAX)
        {
            text.Append("}");
            return;
        }
        if (type == THORN_TYPE_USER_EVENT)
            text.AppendSeconds(",  {duration = %.3f", (double)desc.DurationMs);
        else if (type != THORN_TYPE_START_MOTION)
            text.AppendSeconds(", {duration = %.3f", (double)desc.DurationMs);

        switch (type)
        {
        case THORN_TYPE_USER_EVENT: SaveUserEvent(text, desc, comContext); break;
        case THORN_TYPE_START_SOUND: SaveSound(text, desc); break;
        case THORN_TYPE_LIGHT_PROP_ANIM: SaveLightPropAnim(text, desc); break;
        case THORN_TYPE_CAMERA_PROP_ANIM: SaveCameraPropAnim(text, desc); break;
        case THORN_TYPE_PATH_ANIM: SavePathAnim(text, desc); break;
        case THORN_TYPE_SPATIAL_PROP_ANIM: SaveSpatialPropAnim(text, desc); break;
        case THORN_TYPE_ATTACH_ENTITY: SaveAttach(text, desc); break;
        case THORN_TYPE_CONNECT_HARDPOINTS: SaveConnect(text, desc); break;
        case THORN_TYPE_START_MOTION: SaveMotion(text, desc, primary); break;
        case THORN_TYPE_START_IK: SaveIk(text, desc); break;
        case THORN_TYPE_START_SUB_SCENE: SaveSubScene(text, desc); break;
        case THORN_TYPE_START_PSYS: SaveEventFlags(text, desc); break;
        case THORN_TYPE_PSYS_PROP_ANIM: SavePsysPropAnim(text, desc); break;
        case THORN_TYPE_AUDIO_PROP_ANIM: SaveAudioPropAnim(text, desc); break;
        case THORN_TYPE_FOG_PROP_ANIM: SaveFogPropAnim(text, desc); break;
        case THORN_TYPE_REVERB_PROP_ANIM: SaveReverbPropAnim(text, desc); break;
        case THORN_TYPE_FLOOR_HEIGHT_ANIM: SaveFloorHeightAnim(text, desc); break;
        case THORN_TYPE_SUBTITLE: SaveSubtitle(text, desc); break;
        default: break;
        }
        text.Append("}}");
    }
} // namespace

// Write live entities in handle order and events in master order. Write errors
// do not change the result once the file system has been accepted.
Genresult ThornScene::SaveToFileSystem(IFileSystem* fileSystem, IThornComContext* comContext,
                                       unsigned int savedDurationMs)
{
    if (fileSystem == nullptr)
        return GR_GENERIC;

    ThornSaveText text;
    text.AppendSeconds("duration = %.3f;\r\n\r\n", (double)savedDurationMs);
    text.Append("entities =\r\n{\r\n");
    bool wroteEntity = false;
    for (unsigned int ordinal = 0; ordinal < LiveEntityCount(); ++ordinal)
    {
        const int index = EntityHandle((int)ordinal);
        if (index == THORN_NO_ENTITY)
            continue;
        if (SaveEntity(text, *this, index, wroteEntity))
            wroteEntity = true;
    }
    text.Append("\r\n};\r\n\r\nevents =\r\n{");
    for (unsigned int index = 0; index < EventCount(); ++index)
        SaveEvent(text, *this, index, comContext);
    text.Append("\r\n};\r\n");
    text.WriteTo(*fileSystem);
    return GR_OK;
}
