// The property sets of the effect nodes.
//
// Not standalone: included from AlchemyInternal.h, whose includes and earlier declarations it
// relies on.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"
#include "DACOM/CountedComponent.h"

namespace AlchemyImpl
{
    // ---- Node property sets ---------------------------------------------------------------
    // The properties of a node are in an object of their own, the property set. A node and all its
    // clones share one set. The .ale reader writes the properties, and the nodes read them every
    // frame. A property is found by the hash of its name. A getter or setter of the wrong kind
    // returns GR_ALE_CREATE_FAIL.

    // The kind of a property. Files store these numbers. In .ale version 1.0, FX_PROP_SINGLE_RAMP,
    // FX_PROP_COLOR_RAMP and FX_PROP_ANIMATED_SINGLE stand for the ramps of these
    // (RemapNodeLibKind).
    enum FXPropKind : unsigned long
    {
        FX_PROP_BOOL = 0x1,
        FX_PROP_INT = 0x2,
        FX_PROP_FLOAT = 0x3,
        FX_PROP_SINGLE_RAMP = 0x100,
        FX_PROP_COLOR_RAMP = 0x101,
        FX_PROP_ANIMATED_SINGLE = 0x102,
        FX_PROP_NAME = 0x103,
        FX_PROP_PAIR = 0x104,
        FX_PROP_TRANSFORM = 0x105,
        FX_PROP_SINGLE_RAMP_RAMP = 0x200,
        FX_PROP_COLOR_RAMP_RAMP = 0x201,
        FX_PROP_ANIMATED_SINGLE_RAMP = 0x202
    };

    struct NodePropertyRow;

    // A result other than 0 ends the enumeration, which returns it.
    typedef int (*NodePropertyRowCallback)(const NodePropertyRow* row, void* context);

    struct IFxNodePropertySet : IDAComponent
    {
        virtual Genresult DACOM_API SetInstanceName(const char* name) = 0;
        virtual Genresult DACOM_API GetInstanceName(const char** out) const = 0;
        virtual Genresult DACOM_API GetInstanceNameHash(unsigned long* out) = 0;
        // The getters of ramps and transforms return the set's own object with a reference; the
        // caller changes it in place.
        virtual Genresult DACOM_API GetPropTransform(unsigned long hash,
                                                     IAnimatedTransform** out) const = 0;
        virtual Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) = 0;
        virtual Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) = 0;
        virtual Genresult DACOM_API GetPropInt(unsigned long hash, unsigned long* out) = 0;
        virtual Genresult DACOM_API SetPropInt(unsigned long hash, unsigned long value) = 0;
        virtual Genresult DACOM_API GetPropFloat(unsigned long hash, float* out) = 0;
        virtual Genresult DACOM_API SetPropFloat(unsigned long hash, float value) = 0;
        virtual Genresult DACOM_API GetPropPair(unsigned long hash, unsigned long* out2) = 0;
        virtual Genresult DACOM_API SetPropPair(unsigned long hash,
                                                const unsigned long* in2) = 0;
        // No set has properties of these three kinds.
        virtual Genresult DACOM_API GetPropColorRamp(unsigned long hash, IRampColor** out) const = 0;
        virtual Genresult DACOM_API GetPropSingleRamp(unsigned long hash, IRampSingle** out) const = 0;
        virtual Genresult DACOM_API GetPropAnimatedSingle(unsigned long hash,
                                                          IFxAnimatedSingle** out) const = 0;
        virtual Genresult DACOM_API GetPropName(unsigned long hash, const char** out) const = 0;
        virtual Genresult DACOM_API SetPropName(unsigned long hash, const char* name) = 0;
        virtual Genresult DACOM_API GetPropColorRampRamp(unsigned long hash,
                                                         IRampColorRamp** out) const = 0;
        virtual Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                          INestedSingleRamp** out) const = 0;
        virtual Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                              INestedSingleRamp** out) const = 0;
        // The rows of the base class come first.
        virtual int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) = 0;
    };

    // A property as an editor sees it. Minimum and Maximum do not limit the value.
    struct NodePropertyRow
    {
        const char* Name;
        unsigned long Hash;
        unsigned long Kind;
        float Minimum;
        float Maximum;
    };

    // No upper limit; negated, no lower limit.
    const float NODE_PROPERTY_ROW_MAX = FLT_MAX;

    // A string with the CRC of its name.
    struct FXHashedName
    {
        unsigned long Hash;
        char* Buffer;
        unsigned long Length;
        unsigned long Capacity;

        FXHashedName();
        ~FXHashedName();
        void Assign(const char* text);
        void ReleaseBuffer();

    private:
        bool m_BufferReleased = false;

        FXHashedName(const FXHashedName&) = delete;
        FXHashedName& operator=(const FXHashedName&) = delete;
    };

    // The properties every node has. The beam field uses this class as it is.
    class CFXNodePropertySet : public CCountedComponent<CFXNodePropertySet, IFxNodePropertySet>
    {
    public:
        CFXNodePropertySet();
        virtual ~CFXNodePropertySet();

        IDAComponent* FindInterface(const char* iid);

        Genresult DACOM_API SetInstanceName(const char* text) override;
        Genresult DACOM_API GetInstanceName(const char** out) const override;
        Genresult DACOM_API GetInstanceNameHash(unsigned long* out) override;
        Genresult DACOM_API GetPropTransform(unsigned long hash, IAnimatedTransform** out) const override;
        Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) override;
        Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) override;
        Genresult DACOM_API GetPropInt(unsigned long hash, unsigned long* out) override;
        Genresult DACOM_API SetPropInt(unsigned long hash, unsigned long value) override;
        Genresult DACOM_API GetPropFloat(unsigned long hash, float* out) override;
        Genresult DACOM_API SetPropFloat(unsigned long hash, float value) override;
        Genresult DACOM_API GetPropPair(unsigned long hash, unsigned long* out2) override;
        Genresult DACOM_API SetPropPair(unsigned long hash, const unsigned long* in2) override;
        Genresult DACOM_API GetPropColorRamp(unsigned long hash, IRampColor** out) const override;
        Genresult DACOM_API GetPropSingleRamp(unsigned long hash, IRampSingle** out) const override;
        Genresult DACOM_API GetPropAnimatedSingle(unsigned long hash,
                                                  IFxAnimatedSingle** out) const override;
        Genresult DACOM_API GetPropName(unsigned long hash, const char** out) const override;
        Genresult DACOM_API SetPropName(unsigned long hash, const char* text) override;
        Genresult DACOM_API GetPropColorRampRamp(unsigned long hash, IRampColorRamp** out) const override;
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) const override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

        // <windows.h> defines GetClassName as a macro.
        const FXHashedName& GetNodeClassName() const { return m_ClassName; }
        void AssignNodeClassName(const char* text) { m_ClassName.Assign(text); }
        IAnimatedTransform* GetTransform() const { return m_Transform.Pointer; }
        float GetLifeSpan() const { return m_LifeSpan; }

    private:
        FXHashedName m_ClassName;      // Node_ClassName, read-only
        ComReference<IAnimatedTransform> m_Transform; // Node_Transform
        FXHashedName m_Name;            // Node_Name
        float m_LifeSpan;                // Node_LifeSpan in seconds, 3.0 at first

    protected:
        // The interface ID that FindInterface accepts besides IDAComponent.
        virtual const char* PrimaryIID() const;

        // Ends at the row with hash 0 or at the first result other than 0.
        static int WalkPropertyRows(const NodePropertyRow* rows, NodePropertyRowCallback callback,
                                    void* context);

    private:

        CFXNodePropertySet(const CFXNodePropertySet&) = delete;
        CFXNodePropertySet& operator=(const CFXNodePropertySet&) = delete;
    };

    // The set of FxNode. It answers to the ID of IFxNode, not to that of IFxNodePropertySet.
    class CFXNodeOwnPropertySet final : public CFXNodePropertySet
    {
    protected:
        const char* PrimaryIID() const override;
    };

    // The base of the property sets of all appearances: Appearance_LODCurve, 1.0 at first.
    class CFXAppearancePropertySet : public CFXNodePropertySet
    {
    public:
        CFXAppearancePropertySet();

        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) const override;

        ComReference<INestedSingleRamp> EffectScaleRamp; // Appearance_LODCurve
    };
}
