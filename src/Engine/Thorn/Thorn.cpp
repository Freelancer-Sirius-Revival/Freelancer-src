// The DLL entry and the component factories of Thorn: DllMain registers the script engine and
// the curve and spline path factories (fifteen components) with DACOM and opens the Lua state.
// The script engine object is in ScriptEngine.cpp. Declarations are in ThornInternal.h and the
// architecture in docs/re/thorn.md.
//
// Retail: Thorn.dll, Src\THORN\Thorn.cpp and the DllMain parts of ParamCurve.cpp, SplinePath.cpp.

#include "ThornInternal.h"
#include "Decomp/TextOrEmpty.h"
#include "DACOM/DacomComponentFactory.h"

#include <cstring>
#include <new>

// The DLL exports no names; its components are reached through DACOM registration.

// The math engine holds no state, so all Thorn code shares one cache. A failed creation leaves
// the cache empty, and the next call tries again.
CI3DMathEngine* AcquireThornMathEngine()
{
    static CI3DMathEngine* s_MathEngine = nullptr;
    return MathEngineCached(s_MathEngine);
}

void ThornFdump(const char* message)
{
    if (message != nullptr)
        OutputDebugStringA(message);
    if (g_Fdump != nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              __FILE__, __LINE__,
              TextOrEmpty(message));
    }
}

bool ThornNameEqual(const char* left, const char* right)
{
    if (left == nullptr || right == nullptr)
        return false;
    // The IID-table lookups that use it compare case-insensitively.
    return _stricmp(left, right) == 0;
}

// Constants local to this file.
namespace
{
    constexpr int HERMITE_LINEAR_REGISTRATION_INDEX = 6;
} // namespace

// Types and helpers local to this file.
namespace
{
    // The Lua 3.2 process state is in ThornLuaLoadParser.cpp.

    enum ThornFactoryKind
    {
        KIND_SCRIPT_ENGINE,
        KIND_PARAM_CURVE,
        KIND_SPLINE_POS,
        KIND_SPLINE_ORIENT,
    };

    // QueryInterface (an exact, case-sensitive compare with the factory interface name), AddRef
    // and Release are CDacomComponentFactory's.
    class CThornFactory final : public CDacomComponentFactory
    {
    public:
        CThornFactory(const char* name, ThornFactoryKind kind, bool deadSecondLinear)
            : CDacomComponentFactory(name), m_Kind(kind), m_DeadSecondLinear(deadSecondLinear)
        {
        }

        // The spline paths and the script engine are created the same way: allocate and
        // construct the object, set its controlling unknown, and with an outer object write the
        // inner unknown to the descriptor's InnerOut. The name compare is case-sensitive.
        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            if (desc->Size != AGG_DESC_SIZE_THORN)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }

            if (std::strcmp(desc->InterfaceName, Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AggregatedComponentDesc* extended = static_cast<AggregatedComponentDesc*>(desc);

            IDAComponent* object = nullptr;
            IDAComponent* inner = nullptr;
            if (m_Kind == KIND_SCRIPT_ENGINE)
            {
                object = ThornCreateScriptEngine(extended->Outer, &inner);
                if (object == nullptr)
                {
                    *instance = nullptr;
                    return GR_OUT_OF_MEMORY;
                }
            }
            else if (m_Kind == KIND_PARAM_CURVE)
            {
                // Curves do not aggregate: neither Outer nor InnerOut of the descriptor is read.
                object = ThornCreateParamCurve(Name, m_DeadSecondLinear);
                if (object == nullptr)
                {
                    *instance = nullptr;
                    return GR_OUT_OF_MEMORY;
                }
            }
            else if (m_Kind == KIND_SPLINE_POS || m_Kind == KIND_SPLINE_ORIENT)
            {
                // Only allocation failure returns -4 here; math is acquired lazily by spline
                // operations.
                object = ThornCreateSplinePath(Name, m_Kind == KIND_SPLINE_ORIENT, extended->Outer,
                                               &inner);
                if (object == nullptr)
                {
                    *instance = nullptr;
                    return GR_OUT_OF_MEMORY;
                }
            }
            else
            {
                return GR_GENERIC;
            }

            if (m_Kind != KIND_PARAM_CURVE && extended->Outer != nullptr)
                *extended->InnerOut = inner;

            *instance = object;
            return GR_OK;
        }

    private:
        ThornFactoryKind m_Kind;
        bool m_DeadSecondLinear;
    };

    struct ThornFactoryWarning
    {
        const char* Message;
        int Line;
    };

    struct ThornCurveRegistration
    {
        const char* Name;
        ThornFactoryWarning RegisterFailure;
        ThornFactoryWarning AllocationFailure;
    };

    const ThornCurveRegistration PARAM_CURVE_REGISTRATIONS[] = {
        {"CatmullRomPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_CR_PCurve component!\n", __LINE__},
         {"ParamCurve: DllMain: unable to create CLSID_CR_PCurve component factory!\n", __LINE__}},
        {"ThornParamCurve",
         {"ParamCurve: DllMain: unable to register CLSID_THORN_CR_PCurve component!\n", __LINE__},
         {"ParamCurve: DllMain: unable to create CLSID_CR_PCurve component factory!\n", __LINE__}},
        {"LinearPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_LinearPCurve component!\n", __LINE__},
         {"ParamCurve: DllMain: unable to create CLSID_LinearPCurve component factory!\n", __LINE__}},
        {"ThornLPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_ThornLPCurve component!\n", __LINE__},
         {"ParamCurve: DllMain: unable to create CLSID_LinearPCurve component factory!\n", __LINE__}},
        {"SmoothPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_Smooth_PCurve component!\n", __LINE__},
         {"ParamCurve: DllMain: unable to create CLSID_Smooth_PCurve component factory!\n", __LINE__}},
        {"StepPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_Step_PCurve component!\n", __LINE__},
         {"ParamCurve: DllMain: unable to create CLSID_Step_PCurve component factory!\n", __LINE__}},
        {"LinearPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_Linear_PCurve component!\n", __LINE__},
         {"ParamCurve: DllMain: unable to create CLSID_Linear_PCurve component factory!\n", __LINE__}},
        {"RampUpPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_RampUp_PCurve component!\n", __LINE__},
         {"ParamCurve: DllMain: unable to create CLSID_Linear_PCurve component factory!\n", __LINE__}},
        {"RampDownPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_RampDown_PCurve component!\n", __LINE__},
         {"ParamCurve: DllMain: unable to create CLSID_RampDown_PCurve component factory!\n", __LINE__}},
        {"BumpOutPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_BumpOut_PCurve component!\n", __LINE__},
         {"ParamCurve: DllMain: unable to create CLSID_BumpOut_PCurve component factory!\n", __LINE__}},
        {"BumpInPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_BumpIn_PCurve component!\n", __LINE__},
         {"ParamCurve: DllMain: unable to create CLSID_BumpIn_PCurve component factory!\n", __LINE__}},
        {"FreeFormPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_FreeForm_PCurve component!\n", __LINE__},
         {"ParamCurve: DllMain: unable to create CLSID_FreeForm_PCurve component factory!\n", __LINE__}},
    };

    const char* const SPLINE_NAMES[] = {
        "CV_CRSplinePath",
        "CV_CROrientationSplinePath",
    };

    void RegisterOneFactory(const char* name, ThornFactoryKind kind,
                            bool deadSecondLinear, const ThornCurveRegistration* warnings)
    {
        CThornFactory* factory =
            new (std::nothrow) CThornFactory(name, kind, deadSecondLinear);
        if (factory == nullptr)
        {
            if (warnings != nullptr)
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                      __FILE__, warnings->AllocationFailure.Line,
                      warnings->AllocationFailure.Message);
            return;
        }

        ICOManager* manager = DACOM_Acquire();
        const Genresult result =
            manager->RegisterComponent(factory, name, reinterpret_cast<void*>(THORN_REGISTER_PRIORITY));
        if (result != GR_OK && warnings != nullptr)
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  __FILE__, warnings->RegisterFailure.Line,
                  warnings->RegisterFailure.Message);
        factory->Release();
    }

    // Keep both LinearPCurve registrations in order. The second uses a separate factory.
    void RegisterParamCurveComponents()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  __FILE__, __LINE__, "register_param_curve_components: unable to get DACOM!\n");
            return;
        }

        const int count = (int)(sizeof(PARAM_CURVE_REGISTRATIONS) / sizeof(PARAM_CURVE_REGISTRATIONS[0]));
        for (int index = 0; index < count; ++index)
        {
            const ThornCurveRegistration& registration = PARAM_CURVE_REGISTRATIONS[index];
            const bool deadSecondLinear = index == HERMITE_LINEAR_REGISTRATION_INDEX;
            RegisterOneFactory(registration.Name, KIND_PARAM_CURVE, deadSecondLinear, &registration);
        }
    }

    void RegisterSplinePathComponents()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  __FILE__, __LINE__, "register_spline_path_components: unable to get DACOM!\n");
            return;
        }

        const int count = (int)(sizeof(SPLINE_NAMES) / sizeof(SPLINE_NAMES[0]));
        for (int index = 0; index < count; ++index)
        {
            const ThornFactoryKind kind = index == 0 ? KIND_SPLINE_POS : KIND_SPLINE_ORIENT;
            RegisterOneFactory(SPLINE_NAMES[index], kind, false, nullptr);
        }
    }

    // Only the script factory opens Lua. Curve and path registration still runs if
    // allocation of that factory fails.
    void RegisterThornComponents()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  __FILE__, __LINE__, "Thorn: DllMain: unable to get DACOM!\n");
            return;
        }

        CThornFactory* scriptFactory =
            new (std::nothrow) CThornFactory(NAME_SCRIPT_ENGINE, KIND_SCRIPT_ENGINE, false);
        if (scriptFactory != nullptr)
        {
            manager = DACOM_Acquire();
            manager->RegisterComponent(scriptFactory, NAME_SCRIPT_ENGINE,
                                       reinterpret_cast<void*>(THORN_REGISTER_PRIORITY));
            scriptFactory->Release();
            ThornLuaOpen();
        }

        RegisterParamCurveComponents();
        RegisterSplinePathComponents();
    }
} // namespace

// Retail: 0x06f3b8b0
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        RegisterThornComponents();
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        ThornLuaClose();
    }
    return TRUE;
}
