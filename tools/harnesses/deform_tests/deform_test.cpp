// deform_test.exe: loads Deformable2.dll through DACOM with fake engine, animation, channel,
// renderer, pipeline, buffer, material and camera interfaces, and writes a deterministic log.
//
//   deform_test --bin <folder> --data <DATA folder> [--out <log>] ik [<dfm relative to DATA>]
//   deform_test --bin <folder> --data <DATA folder> [--out <log>] dfm [<file or folder>...]
//
// ik:  one character instance; aims (IDeformable::StartAim) over a synthetic joint chain of the
//      fake engine, driven the way EngBase's mixer drives them: each step calls the CIkEvent's
//      IChannelOwner::Apply once per joint channel in chain order and stores the answered
//      quaternion as the joint's parameters. Every joint's quaternion and world pose is logged
//      per step, with the engine calls of the step (which show which solver ran and how many
//      rounds it took).
// dfm: every .dfm below the given paths (default: all of DATA): Create, then per LOD a forced
//      draw with bones at identity and an incremental draw with posed bones. The fake vertex
//      and index buffers keep what the module writes; the log has the tables the module hands
//      to CopyVertices, the skinned vertex stream, the index stream, the face group submits,
//      the UV deformation rows the eye groups bind, GetMeshStats and GetBoundSphere.
//
// Each case starts with a line "group <mode> <name>"; the runner hashes each group. The last
// stdout line is "hash <sha256> lines <count>". No pointer value reaches the log.

#include "deform_common.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>

using namespace deform_test;

namespace
{
    Log s_Log;
    std::map<std::string, int> s_Calls;
    std::map<std::string, int> s_Unexpected;
    // The first calls of an IK step, in order, while s_Tracing is set.
    bool s_Tracing = false;
    std::vector<std::string> s_Trace;

    void CountCall(const char* name)
    {
        ++s_Calls[name];
        if (s_Tracing && s_Trace.size() < 16)
        {
            s_Trace.push_back(name);
        }
    }

    std::string CountsText(const std::map<std::string, int>& now, const std::map<std::string, int>& before)
    {
        std::string out;
        for (const auto& entry : now)
        {
            std::map<std::string, int>::const_iterator old = before.find(entry.first);
            const int delta = entry.second - (old == before.end() ? 0 : old->second);
            if (delta == 0)
            {
                continue;
            }
            char text[160];
            std::snprintf(text, sizeof(text), "%s%s=%d", out.empty() ? "" : " ", entry.first.c_str(), delta);
            out += text;
        }
        return out.empty() ? std::string("none") : out;
    }

    bool SameIid(const char* left, const char* right)
    {
        return std::strcmp(left, right) == 0;
    }

    const abi::Matrix IDENTITY_MATRIX = {{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};

    // Row-major product left * right, summed in double and rounded once per cell.
    abi::Matrix MulMatrix(const abi::Matrix& left, const abi::Matrix& right)
    {
        abi::Matrix out;
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
            {
                double sum = 0.0;
                for (int k = 0; k < 3; ++k)
                {
                    sum += (double)left.e[row][k] * (double)right.e[k][col];
                }
                out.e[row][col] = (float)sum;
            }
        }
        return out;
    }

    abi::Vector MulVector(const abi::Matrix& matrix, const abi::Vector& vector)
    {
        abi::Vector out;
        out.x = (float)((double)matrix.e[0][0] * vector.x + (double)matrix.e[0][1] * vector.y + (double)matrix.e[0][2] * vector.z);
        out.y = (float)((double)matrix.e[1][0] * vector.x + (double)matrix.e[1][1] * vector.y + (double)matrix.e[1][2] * vector.z);
        out.z = (float)((double)matrix.e[2][0] * vector.x + (double)matrix.e[2][1] * vector.y + (double)matrix.e[2][2] * vector.z);
        return out;
    }

    // The rotation of a (w, x, y, z) quaternion, scaled by 2 / |q|^2.
    abi::Matrix QuatToMatrix(const abi::Quaternion& q)
    {
        const double norm = (double)q.w * q.w + (double)q.x * q.x + (double)q.y * q.y + (double)q.z * q.z;
        const double s = norm > 0.0 ? 2.0 / norm : 0.0;
        const double xx = q.x * s * q.x, yy = q.y * s * q.y, zz = q.z * s * q.z;
        const double xy = q.x * s * q.y, xz = q.x * s * q.z, yz = q.y * s * q.z;
        const double wx = q.w * s * q.x, wy = q.w * s * q.y, wz = q.w * s * q.z;
        abi::Matrix out;
        out.e[0][0] = (float)(1.0 - (yy + zz));
        out.e[0][1] = (float)(xy - wz);
        out.e[0][2] = (float)(xz + wy);
        out.e[1][0] = (float)(xy + wz);
        out.e[1][1] = (float)(1.0 - (xx + zz));
        out.e[1][2] = (float)(yz - wx);
        out.e[2][0] = (float)(xz - wy);
        out.e[2][1] = (float)(yz + wx);
        out.e[2][2] = (float)(1.0 - (xx + yy));
        return out;
    }

    // ------------------------------------------------------------------------------------
    // Fakes
    // ------------------------------------------------------------------------------------

    // A component without interfaces of its own; also the engine's search path.
    class FakeComponent : public abi::IDAComponent
    {
    public:
        abi::Genresult __stdcall QueryInterface(const char*, void** out) override
        {
            *out = nullptr;
            return abi::GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override { return 1; }
    };

    class FakeAnimation : public abi::IAnimation2
    {
    public:
        abi::Genresult __stdcall QueryInterface(const char* iid, void** out) override
        {
            abi::UnexpectedCall((std::string("IAnimation2::QueryInterface ") + iid).c_str());
            *out = nullptr;
            return abi::GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override { return 1; }
        unsigned long __stdcall RegisterHandle(unsigned long key) override
        {
            CountCall("IAnimation2::RegisterHandle");
            m_Registered.insert(key);
            return 0;
        }
        unsigned long __stdcall HasHandle(unsigned long key, unsigned char* out) override
        {
            CountCall("IAnimation2::HasHandle");
            *out = m_Registered.count(key) != 0 ? 1 : 0;
            return 0;
        }
        unsigned long __stdcall UnregisterHandle(unsigned long key) override
        {
            CountCall("IAnimation2::UnregisterHandle");
            return m_Registered.erase(key) != 0 ? 0 : 0xffffffff;
        }

    private:
        std::set<unsigned long> m_Registered;
    };

    // A typed channel the module created; the test plays the mixer's part.
    struct FakeChannelRecord
    {
        abi::IChannelOwner* Owner;
        unsigned long Type;
        abi::ChannelBinding Binding;
        long MixerKey;
        abi::ChannelPlayHeader Header;
        bool Alive;
    };

    class FakeChannel : public abi::IChannel
    {
    public:
        abi::Genresult __stdcall QueryInterface(const char* iid, void** out) override
        {
            abi::UnexpectedCall((std::string("IChannel::QueryInterface ") + iid).c_str());
            *out = nullptr;
            return abi::GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override { return 1; }
        unsigned long __stdcall CreateTyped(void* owner, unsigned long type, const abi::ChannelBinding* binding,
                                            long mixerKey) override
        {
            CountCall("IChannel::CreateTyped");
            const unsigned long key = m_NextKey++;
            FakeChannelRecord& record = m_Channels[key];
            record.Owner = static_cast<abi::IChannelOwner*>(owner);
            record.Type = type;
            record.Binding = *binding;
            record.MixerKey = mixerKey;
            record.Header = abi::ChannelPlayHeader{};
            record.Alive = true;
            m_Created.push_back(key);
            return key;
        }
        unsigned long __stdcall Destroy(unsigned long key) override
        {
            CountCall("IChannel::Destroy");
            std::map<unsigned long, FakeChannelRecord>::iterator found = m_Channels.find(key);
            if (found == m_Channels.end() || !found->second.Alive)
            {
                abi::UnexpectedCall("IChannel::Destroy(unknown key)");
                return 0;
            }
            found->second.Alive = false;
            return 0;
        }
        unsigned char __stdcall Play(unsigned long key, const abi::ChannelPlayHeader* header) override
        {
            CountCall("IChannel::Play");
            m_Channels[key].Header = *header;
            return 1;
        }
        unsigned char __stdcall InMixer(unsigned long) override
        {
            CountCall("IChannel::InMixer");
            return 0;
        }

        FakeChannelRecord& Channel(unsigned long key) { return m_Channels[key]; }
        // The keys CreateTyped answered since the last call.
        std::vector<unsigned long> TakeCreated()
        {
            std::vector<unsigned long> created;
            created.swap(m_Created);
            return created;
        }

    private:
        std::map<unsigned long, FakeChannelRecord> m_Channels;
        std::vector<unsigned long> m_Created;
        unsigned long m_NextKey = 0x100;
    };

    class FakeRenderer : public abi::IRenderer2
    {
    public:
        abi::Genresult __stdcall QueryInterface(const char*, void** out) override
        {
            *out = nullptr;
            return abi::GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override { return 1; }
        int __stdcall RenderInstance(void*, abi::InstanceIndex, float threshold, unsigned long flags,
                                     const abi::Transform* xform, void*) override
        {
            CountCall("IRenderer2::RenderInstance");
            s_Log.Line("render instance threshold %08x flags %lx xform %s", FloatBits(threshold), flags,
                       xform != nullptr ? "set" : "null");
            return abi::SPHERE_INSIDE;
        }
    };

    // One engine instance: a skeleton bone (parent: the skeleton root) or a joint of the IK
    // chain (with a joint block and joint parameters).
    struct FakeInstance
    {
        abi::InstanceIndex Parent;
        abi::ArchetypeIndex Archetype;
        abi::IEngineInstance* Callbacks;
        bool HasJoint;
        abi::EngineJointBlock Joint;
        abi::Quaternion JointQuat;
        abi::Vector WorldPos;
        abi::Matrix WorldRot;
        bool Alive;
    };

    class FakeEngine : public abi::IEngine
    {
    public:
        FakeEngine()
        {
            m_UnknownJoint = abi::EngineJointBlock{};
            m_UnknownJoint.Type = 0xffffffff;
            m_UnknownJoint.Orient = IDENTITY_MATRIX;
        }

        void Connect(abi::IEngineComponent* component, FakeAnimation* animation, FakeChannel* channel,
                     FakeRenderer* renderer)
        {
            m_Component = component;
            m_Animation = animation;
            m_Channel = channel;
            m_Renderer = renderer;
        }

        abi::Genresult __stdcall QueryInterface(const char* iid, void** out) override
        {
            CountCall("IEngine::QueryInterface");
            *out = nullptr;
            if (SameIid(iid, abi::IID_IEngine))
            {
                *out = static_cast<abi::IEngine*>(this);
            }
            else if (SameIid(iid, abi::IID_IAnimation2))
            {
                *out = static_cast<abi::IAnimation2*>(m_Animation);
            }
            else if (SameIid(iid, abi::IID_IChannel))
            {
                *out = static_cast<abi::IChannel*>(m_Channel);
            }
            else if (SameIid(iid, abi::IID_IRenderer))
            {
                *out = static_cast<abi::IRenderer2*>(m_Renderer);
            }
            else if (SameIid(iid, abi::IID_IHardpoint))
            {
                CountCall("IEngine::QueryInterface(IHardpoint) refused");
                return abi::GR_INTERFACE_UNSUPPORTED;
            }
            else
            {
                abi::UnexpectedCall((std::string("IEngine::QueryInterface ") + iid).c_str());
                return abi::GR_INTERFACE_UNSUPPORTED;
            }
            return abi::GR_OK;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override { return 1; }

        abi::Genresult __stdcall SetFilesystem(abi::IDAComponent*) override
        {
            CountCall("IEngine::SetFilesystem");
            return abi::GR_OK;
        }
        abi::Genresult __stdcall GetSearchPath(abi::IDAComponent** out) override
        {
            CountCall("IEngine::GetSearchPath");
            *out = &m_SearchPath;
            return abi::GR_OK;
        }
        // Bone archetypes collect until a "skel_" archetype takes them as its bones.
        abi::ArchetypeIndex __stdcall CreateArchetypeHandle(abi::NameKey* name, abi::IFileSystem*) override
        {
            CountCall("IEngine::CreateArchetypeHandle");
            const abi::ArchetypeIndex archetype = m_NextArchetype++;
            const char* text = name->Name != nullptr ? name->Name : "";
            if (_strnicmp(text, "skel_", 5) == 0)
            {
                m_SkeletonBones[archetype] = m_PendingBones;
                m_PendingBones.clear();
            }
            else
            {
                if (m_LogBones)
                {
                    s_Log.Line("bone %d %s crc %08lx", (int)m_PendingBones.size(), text, name->CRC);
                }
                m_PendingBones.push_back(archetype);
            }
            return archetype;
        }
        unsigned long __stdcall ReleaseHandle(abi::ArchetypeIndex) override
        {
            CountCall("IEngine::ReleaseHandle");
            return 0;
        }
        abi::Genresult __stdcall QueryEngineComponent(abi::ArchetypeIndex, const char*, void** out) override
        {
            CountCall("IEngine::QueryEngineComponent");
            *out = nullptr;
            return abi::GR_GENERIC;
        }
        // A skeleton archetype gives the root bone and one child per further bone; each bone
        // instance is announced to the component, which binds it (CDeformable::CreateInstance).
        abi::InstanceIndex __stdcall CreateInstance(abi::ArchetypeIndex archetype, abi::IEngineInstance*) override
        {
            CountCall("IEngine::CreateInstance");
            std::map<abi::ArchetypeIndex, std::vector<abi::ArchetypeIndex>>::iterator skeleton =
                m_SkeletonBones.find(archetype);
            if (skeleton == m_SkeletonBones.end() || skeleton->second.empty())
            {
                const abi::InstanceIndex single = NewInstance(abi::INVALID_INSTANCE_INDEX, archetype);
                m_Bones.push_back(single);
                return single;
            }
            const std::vector<abi::ArchetypeIndex> bones = skeleton->second;
            abi::InstanceIndex root = abi::INVALID_INSTANCE_INDEX;
            for (size_t index = 0; index < bones.size(); ++index)
            {
                const abi::InstanceIndex instance = NewInstance(root, bones[index]);
                if (index == 0)
                {
                    root = instance;
                    m_Root = instance;
                }
                m_Bones.push_back(instance);
                m_Component->CreateInstance(instance, bones[index]);
            }
            return root;
        }
        abi::Genresult __stdcall DestroyInstance(abi::InstanceIndex instance) override
        {
            CountCall("IEngine::DestroyInstance");
            Kill(instance);
            return abi::GR_OK;
        }
        abi::Genresult __stdcall SetInstanceTransform(abi::InstanceIndex instance, abi::IEngineInstance* callbacks) override
        {
            CountCall("IEngine::SetInstanceTransform");
            FakeInstance* record = Find(instance);
            if (record == nullptr)
            {
                return abi::GR_GENERIC;
            }
            record->Callbacks = callbacks;
            if (callbacks != nullptr)
            {
                callbacks->InitializeInstance(instance);
            }
            return abi::GR_OK;
        }
        const abi::Vector* __stdcall GetInstancePosition(abi::InstanceIndex instance) override
        {
            CountCall("IEngine::GetInstancePosition");
            FakeInstance* record = Update(instance);
            return record != nullptr ? &record->WorldPos : &m_Zero;
        }
        const abi::Matrix* __stdcall GetInstanceOrientation(abi::InstanceIndex instance) override
        {
            CountCall("IEngine::GetInstanceOrientation");
            FakeInstance* record = Update(instance);
            return record != nullptr ? &record->WorldRot : &IDENTITY_MATRIX;
        }
        abi::EngineJointBlock* __stdcall GetInstanceRelative(abi::InstanceIndex instance) override
        {
            CountCall("IEngine::GetInstanceRelative");
            FakeInstance* record = Find(instance);
            if (record == nullptr)
            {
                return &m_UnknownJoint;
            }
            return record->HasJoint ? &record->Joint : nullptr;
        }
        unsigned long __stdcall GetJointParams(abi::InstanceIndex instance, unsigned long, float* out) override
        {
            CountCall("IEngine::GetJointParams");
            FakeInstance* record = Find(instance);
            const abi::Quaternion identity = {1.0f, 0.0f, 0.0f, 0.0f};
            const abi::Quaternion& quat = record != nullptr && record->HasJoint ? record->JointQuat : identity;
            out[0] = quat.w;
            out[1] = quat.x;
            out[2] = quat.y;
            out[3] = quat.z;
            return 1;
        }
        abi::InstanceIndex __stdcall GetInstanceParent(abi::InstanceIndex instance) override
        {
            CountCall("IEngine::GetInstanceParent");
            FakeInstance* record = Find(instance);
            return record != nullptr ? record->Parent : abi::INVALID_INSTANCE_INDEX;
        }

        // ---- test side ----

        void SetLogBones(bool value) { m_LogBones = value; }
        abi::InstanceIndex SkeletonRoot() const { return m_Root; }
        const std::vector<abi::InstanceIndex>& Bones() const { return m_Bones; }
        int AliveCount() const
        {
            int count = 0;
            for (const auto& entry : m_Instances)
            {
                if (entry.second.Alive)
                {
                    count += 1;
                }
            }
            return count;
        }
        void ForgetBones()
        {
            m_Bones.clear();
            m_Root = abi::INVALID_INSTANCE_INDEX;
        }
        abi::IEngineInstance* Callbacks(abi::InstanceIndex instance)
        {
            FakeInstance* record = Find(instance);
            return record != nullptr && record->Alive ? record->Callbacks : nullptr;
        }

        // An instance at a fixed id: a root (no joint) or a joint below parent.
        void AddInstance(abi::InstanceIndex instance, abi::InstanceIndex parent, const abi::EngineJointBlock* joint,
                         const abi::Quaternion& quat, const abi::Vector& rootPos)
        {
            FakeInstance& record = m_Instances[instance];
            record = FakeInstance{};
            record.Parent = parent;
            record.Archetype = -1;
            record.HasJoint = joint != nullptr;
            if (joint != nullptr)
            {
                record.Joint = *joint;
            }
            record.JointQuat = quat;
            record.WorldPos = rootPos;
            record.WorldRot = IDENTITY_MATRIX;
            record.Alive = true;
        }
        // Removes the instances with ids from first on (an earlier IK chain).
        void RemoveInstancesFrom(abi::InstanceIndex first)
        {
            m_Instances.erase(m_Instances.lower_bound(first), m_Instances.end());
        }
        void SetJointQuat(abi::InstanceIndex instance, const float* quat)
        {
            FakeInstance* record = Find(instance);
            if (record != nullptr)
            {
                record->JointQuat = abi::Quaternion{quat[0], quat[1], quat[2], quat[3]};
            }
        }
        const abi::Quaternion* JointQuat(abi::InstanceIndex instance)
        {
            FakeInstance* record = Find(instance);
            return record != nullptr ? &record->JointQuat : nullptr;
        }
        // The world pose of a chain joint, recomputed from its parent: rotation parent *
        // Orient * joint, position parent + parent rotation * ParentPos.
        FakeInstance* Update(abi::InstanceIndex instance)
        {
            FakeInstance* record = Find(instance);
            if (record == nullptr || !record->HasJoint)
            {
                return record;
            }
            FakeInstance* parent = Update(record->Parent);
            const abi::Matrix parentRot = parent != nullptr ? parent->WorldRot : IDENTITY_MATRIX;
            const abi::Vector parentPos = parent != nullptr ? parent->WorldPos : m_Zero;
            record->WorldRot = MulMatrix(MulMatrix(parentRot, record->Joint.Orient), QuatToMatrix(record->JointQuat));
            const abi::Vector arm = MulVector(parentRot, record->Joint.ParentPos);
            record->WorldPos = abi::Vector{(float)((double)parentPos.x + arm.x), (float)((double)parentPos.y + arm.y),
                                           (float)((double)parentPos.z + arm.z)};
            return record;
        }

    private:
        FakeInstance* Find(abi::InstanceIndex instance)
        {
            std::map<abi::InstanceIndex, FakeInstance>::iterator found = m_Instances.find(instance);
            if (found == m_Instances.end())
            {
                CountCall("IEngine (unknown instance)");
                return nullptr;
            }
            return &found->second;
        }
        abi::InstanceIndex NewInstance(abi::InstanceIndex parent, abi::ArchetypeIndex archetype)
        {
            const abi::InstanceIndex instance = m_NextInstance++;
            FakeInstance& record = m_Instances[instance];
            record = FakeInstance{};
            record.Parent = parent;
            record.Archetype = archetype;
            record.WorldRot = IDENTITY_MATRIX;
            record.Alive = true;
            return instance;
        }
        void Kill(abi::InstanceIndex instance)
        {
            FakeInstance* record = Find(instance);
            if (record == nullptr || !record->Alive)
            {
                abi::UnexpectedCall("IEngine::DestroyInstance(dead or unknown)");
                return;
            }
            record->Alive = false;
            record->Callbacks = nullptr;
            for (auto& entry : m_Instances)
            {
                if (entry.second.Parent == instance && entry.second.Alive)
                {
                    Kill(entry.first);
                }
            }
        }

        abi::IEngineComponent* m_Component = nullptr;
        FakeAnimation* m_Animation = nullptr;
        FakeChannel* m_Channel = nullptr;
        FakeRenderer* m_Renderer = nullptr;
        FakeComponent m_SearchPath;
        std::map<abi::InstanceIndex, FakeInstance> m_Instances;
        std::map<abi::ArchetypeIndex, std::vector<abi::ArchetypeIndex>> m_SkeletonBones;
        std::vector<abi::ArchetypeIndex> m_PendingBones;
        std::vector<abi::InstanceIndex> m_Bones;
        abi::InstanceIndex m_Root = abi::INVALID_INSTANCE_INDEX;
        abi::InstanceIndex m_NextInstance = 0x1000;
        abi::ArchetypeIndex m_NextArchetype = 0x100000;
        abi::EngineJointBlock m_UnknownJoint;
        abi::Vector m_Zero = {0.0f, 0.0f, 0.0f};
        bool m_LogBones = false;
    };

    // The aggregate's outer object: it answers the engine, as EngBase's engine object does.
    class FakeOuter : public abi::IDAComponent
    {
    public:
        explicit FakeOuter(FakeEngine* engine) : m_Engine(engine) {}
        abi::Genresult __stdcall QueryInterface(const char* iid, void** out) override
        {
            CountCall("outer::QueryInterface");
            if (SameIid(iid, abi::IID_IEngine))
            {
                *out = static_cast<abi::IEngine*>(m_Engine);
                return abi::GR_OK;
            }
            abi::UnexpectedCall((std::string("outer::QueryInterface ") + iid).c_str());
            *out = nullptr;
            return abi::GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override { return 1; }

    private:
        FakeEngine* m_Engine;
    };

    class FakePipeline : public abi::IRenderPipeline
    {
    public:
        abi::Genresult __stdcall QueryInterface(const char*, void** out) override
        {
            *out = nullptr;
            return abi::GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override { return 1; }
        abi::Genresult __stdcall GetPipelineState(int id, int* out) override
        {
            CountCall("IRenderPipeline::GetPipelineState");
            s_Log.Line("pipeline state %d asked", id);
            *out = 1;
            return abi::GR_OK;
        }
        abi::Genresult __stdcall SetModelview(const abi::Transform* transform) override
        {
            CountCall("IRenderPipeline::SetModelview");
            s_Log.Line("modelview %s", HexFloats(&transform->rotation.e[0][0], 12).c_str());
            return abi::GR_OK;
        }
        abi::Genresult __stdcall SetWorld(const abi::Transform* transform) override
        {
            CountCall("IRenderPipeline::SetWorld");
            s_Log.Line("world %s", HexFloats(&transform->rotation.e[0][0], 12).c_str());
            return abi::GR_OK;
        }
    };

    unsigned int FvfStride(unsigned int fvf)
    {
        unsigned int stride = (fvf & 0x2) != 0 ? 12 : 0;
        if ((fvf & 0x10) != 0)
        {
            stride += 12;
        }
        if ((fvf & 0x40) != 0)
        {
            stride += 4;
        }
        stride += ((fvf >> 8) & 0xf) * 8;
        return stride;
    }

    struct FakeBuffer
    {
        unsigned int Fvf;
        unsigned int Stride;
        std::vector<unsigned char> Bytes;
        unsigned int CopyCount;   // vertices of the last CopyVertices
        unsigned int LockCount;   // elements of the last lock
    };

    // Buffer handles are small numbers, never pointers.
    class FakeVertexBuffers : public abi::IRPVertexBuffer
    {
    public:
        abi::Genresult __stdcall QueryInterface(const char*, void** out) override
        {
            *out = nullptr;
            return abi::GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override { return 1; }
        abi::Genresult __stdcall CreateVB(unsigned int fvf, unsigned int count, unsigned int** out, unsigned int flags) override
        {
            CountCall("IRPVertexBuffer::CreateVB");
            const unsigned int handle = m_NextHandle++;
            FakeBuffer& buffer = m_Buffers[handle];
            buffer.Fvf = fvf;
            buffer.Stride = FvfStride(fvf);
            buffer.Bytes.assign((size_t)count * buffer.Stride, 0);
            buffer.CopyCount = 0;
            buffer.LockCount = 0;
            s_Log.Line("vb create fvf %x count %u flags %x", fvf, count, flags);
            *out = reinterpret_cast<unsigned int*>((uintptr_t)handle);
            return abi::GR_OK;
        }
        abi::Genresult __stdcall DestroyVB(void** handle) override
        {
            CountCall("IRPVertexBuffer::DestroyVB");
            m_Buffers.erase(Key(*handle));
            *handle = nullptr;
            return abi::GR_OK;
        }
        abi::Genresult __stdcall IsVBValid(void* handle) override
        {
            CountCall("IRPVertexBuffer::IsVBValid");
            return m_Buffers.count(Key(handle)) != 0 ? 1 : 0;
        }
        abi::Genresult __stdcall SelectVB(void* handle) override
        {
            CountCall("IRPVertexBuffer::SelectVB");
            return m_Buffers.count(Key(handle)) != 0 ? abi::GR_OK : abi::GR_GENERIC;
        }
        abi::Genresult __stdcall LockVB(void* handle, unsigned int* offset, void** out, unsigned int count) override
        {
            CountCall("IRPVertexBuffer::LockVB");
            FakeBuffer* buffer = Find(handle);
            if (buffer == nullptr || (size_t)count * buffer->Stride > buffer->Bytes.size())
            {
                s_Log.Line("vb lock refused count %u", count);
                return abi::GR_GENERIC;
            }
            *offset = 0;
            *out = buffer->Bytes.data();
            buffer->LockCount = count;
            return abi::GR_OK;
        }
        abi::Genresult __stdcall UnlockVB(void*) override
        {
            CountCall("IRPVertexBuffer::UnlockVB");
            return abi::GR_OK;
        }
        // Writes position, normal and texture coordinates per output vertex as RP8 does for an
        // indexed interleaved source, and logs the source tables (the mesh's loaded data).
        abi::Genresult __stdcall CopyVertices(void* handle, unsigned int* outOffset, const abi::RpVertexSrcDesc* source,
                                              unsigned int start, unsigned int count) override
        {
            CountCall("IRPVertexBuffer::CopyVertices");
            FakeBuffer* buffer = Find(handle);
            if (buffer == nullptr || (size_t)(start + count) * buffer->Stride > buffer->Bytes.size())
            {
                s_Log.Line("vb copy refused start %u count %u", start, count);
                return abi::GR_GENERIC;
            }
            LogSource(*source, count);
            const bool indexed = (source->Flags & 4) != 0;
            for (unsigned int vertex = 0; vertex < count; ++vertex)
            {
                unsigned char* out = buffer->Bytes.data() + (size_t)(*outOffset + start + vertex) * buffer->Stride;
                unsigned int offset = 0;
                const abi::RpVertexStream* streams[3] = {&source->Position, &source->Normal, &source->Tex[0]};
                const unsigned int sizes[3] = {12, 12, 8};
                for (int stream = 0; stream < 3; ++stream)
                {
                    const abi::RpVertexStream* s = streams[stream];
                    if (s->Base != nullptr)
                    {
                        const unsigned long element = indexed && s->IndexArray != nullptr ? s->IndexArray[vertex] : vertex;
                        std::memcpy(out + offset, s->Base + (size_t)element * s->Stride, sizes[stream]);
                    }
                    offset += sizes[stream];
                }
            }
            buffer->CopyCount = count;
            s_Log.Line("vb copied %u: hash %016llx", count,
                       Fnv1a64(buffer->Bytes.data() + (size_t)start * buffer->Stride, (size_t)count * buffer->Stride));
            return abi::GR_OK;
        }

        FakeBuffer* Find(void* handle)
        {
            std::map<unsigned int, FakeBuffer>::iterator found = m_Buffers.find(Key(handle));
            return found != m_Buffers.end() ? &found->second : nullptr;
        }
        // The buffer of the last draw (each part has one).
        FakeBuffer* Last() { return m_Buffers.empty() ? nullptr : &m_Buffers.rbegin()->second; }
        // Handles count from 1 again, so that a file's log does not depend on the files before it.
        void RestartHandles()
        {
            m_Buffers.clear();
            m_NextHandle = 1;
        }

    private:
        static unsigned int Key(void* handle) { return (unsigned int)(uintptr_t)handle; }

        void LogSource(const abi::RpVertexSrcDesc& source, unsigned int count)
        {
            s_Log.Line("copy source flags %x fvf %x srccount %u count %u pos %u/%u/%u normal-offset %d %u/%u/%u diffuse %s tex0 %u/%u/%u tex1 %s",
                       source.Flags, source.SrcFvf, source.SrcCount, count, source.Position.ByteSize,
                       source.Position.Stride, source.Position.Count,
                       (int)(source.Normal.Base - source.Position.Base), source.Normal.ByteSize, source.Normal.Stride,
                       source.Normal.Count, source.Diffuse.Base != nullptr ? "set" : "null", source.Tex[0].ByteSize,
                       source.Tex[0].Stride, source.Tex[0].Count, source.Tex[1].Base != nullptr ? "set" : "null");
            // The interleaved position + normal records (CMeshArchetype::m_Vertices).
            const size_t vertexBytes = (size_t)source.Position.Count * source.Position.Stride;
            s_Log.Line("table vertices %u bytes %u hash %016llx", source.Position.Count, (unsigned int)vertexBytes,
                       Fnv1a64(source.Position.Base, vertexBytes));
            for (unsigned int vertex = 0; vertex < 3 && vertex < source.Position.Count; ++vertex)
            {
                s_Log.Line("  vertex %u %s", vertex,
                           HexFloats(reinterpret_cast<const float*>(source.Position.Base + (size_t)vertex * source.Position.Stride), 6).c_str());
            }
            // Point_indices (m_PointIndices), one per output vertex.
            if (source.Position.IndexArray != nullptr)
            {
                s_Log.Line("table point-indices %u hash %016llx first %s", count,
                           Fnv1a64(source.Position.IndexArray, (size_t)count * 4),
                           HexWords(reinterpret_cast<const unsigned int*>(source.Position.IndexArray), count < 8 ? (int)count : 8).c_str());
            }
            // UV0 (m_UVData) and UV0_indices (m_UVIndices).
            if (source.Tex[0].Base != nullptr)
            {
                const size_t uvBytes = (size_t)source.Tex[0].Count * source.Tex[0].Stride;
                s_Log.Line("table uv %u hash %016llx first %s", source.Tex[0].Count, Fnv1a64(source.Tex[0].Base, uvBytes),
                           HexFloats(reinterpret_cast<const float*>(source.Tex[0].Base),
                                     source.Tex[0].Count < 3 ? (int)source.Tex[0].Count * 2 : 6).c_str());
                if (source.Tex[0].IndexArray != nullptr)
                {
                    s_Log.Line("table uv-indices %u hash %016llx first %s", count,
                               Fnv1a64(source.Tex[0].IndexArray, (size_t)count * 4),
                               HexWords(reinterpret_cast<const unsigned int*>(source.Tex[0].IndexArray), count < 8 ? (int)count : 8).c_str());
                }
            }
            else
            {
                s_Log.Line("table uv none");
            }
        }

        std::map<unsigned int, FakeBuffer> m_Buffers;
        unsigned int m_NextHandle = 1;
    };

    class FakeIndexBuffers : public abi::IRPIndexBuffer
    {
    public:
        abi::Genresult __stdcall QueryInterface(const char*, void** out) override
        {
            *out = nullptr;
            return abi::GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override { return 1; }
        abi::Genresult __stdcall CreateIB(unsigned int count, unsigned int** out, unsigned int flags) override
        {
            CountCall("IRPIndexBuffer::CreateIB");
            const unsigned int handle = m_NextHandle++;
            FakeBuffer& buffer = m_Buffers[handle];
            buffer.Fvf = 0;
            buffer.Stride = 2;
            buffer.Bytes.assign((size_t)count * 2, 0);
            buffer.CopyCount = 0;
            buffer.LockCount = 0;
            s_Log.Line("ib create count %u flags %x", count, flags);
            *out = reinterpret_cast<unsigned int*>((uintptr_t)handle);
            return abi::GR_OK;
        }
        abi::Genresult __stdcall DestroyIB(void** handle) override
        {
            CountCall("IRPIndexBuffer::DestroyIB");
            m_Buffers.erase((unsigned int)(uintptr_t)*handle);
            *handle = nullptr;
            return abi::GR_OK;
        }
        abi::Genresult __stdcall IsIBValid(void* handle) override
        {
            CountCall("IRPIndexBuffer::IsIBValid");
            return m_Buffers.count((unsigned int)(uintptr_t)handle) != 0 ? 1 : 0;
        }
        abi::Genresult __stdcall SelectIB(void* handle, unsigned int baseVertex, unsigned int, unsigned int) override
        {
            CountCall("IRPIndexBuffer::SelectIB");
            if (baseVertex != 0)
            {
                s_Log.Line("ib select base vertex %u", baseVertex);
            }
            return m_Buffers.count((unsigned int)(uintptr_t)handle) != 0 ? abi::GR_OK : abi::GR_GENERIC;
        }
        abi::Genresult __stdcall LockIB(void* handle, unsigned int* offset, void** out, unsigned int count) override
        {
            CountCall("IRPIndexBuffer::LockIB");
            std::map<unsigned int, FakeBuffer>::iterator found = m_Buffers.find((unsigned int)(uintptr_t)handle);
            if (found == m_Buffers.end() || (size_t)count * 2 > found->second.Bytes.size())
            {
                s_Log.Line("ib lock refused count %u", count);
                return abi::GR_GENERIC;
            }
            *offset = 0;
            *out = found->second.Bytes.data();
            found->second.LockCount = count;
            return abi::GR_OK;
        }
        abi::Genresult __stdcall UnlockIB(void*) override
        {
            CountCall("IRPIndexBuffer::UnlockIB");
            return abi::GR_OK;
        }

        FakeBuffer* Last() { return m_Buffers.empty() ? nullptr : &m_Buffers.rbegin()->second; }
        void RestartHandles()
        {
            m_Buffers.clear();
            m_NextHandle = 1;
        }

    private:
        std::map<unsigned int, FakeBuffer> m_Buffers;
        unsigned int m_NextHandle = 1;
    };

    // A material by name; ClassName answers the type of the library's matching name rule.
    class FakeMaterial : public abi::IMaterial
    {
    public:
        FakeMaterial(const std::string& name, const std::string& className)
            : m_Name(name), m_ClassName(className)
        {
        }
        abi::Genresult __stdcall QueryInterface(const char*, void** out) override
        {
            *out = nullptr;
            return abi::GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override
        {
            CountCall("IMaterial::Release");
            return 1;
        }
        // A UV-deformed group passes its UVDeformBinding, which points at the group's row of the
        // mesh's UV deformation table (loaded by LoadUVDeformTables); the row is logged.
        abi::Genresult __stdcall Bind(abi::MaterialSubmitContext* context) override
        {
            CountCall("IMaterial::Bind");
            if (context->MaterialContext != nullptr)
            {
                abi::UVDeformBinding* binding = static_cast<abi::UVDeformBinding*>(context->MaterialContext);
                s_Log.Line("bind %s uv binding: record %s bone %s eye count %lu", m_Name.c_str(),
                           binding->Record != nullptr ? "set" : "null", binding->Bone != nullptr ? "set" : "null",
                           binding->EyeUVTransformCount);
                if (binding->Record != nullptr)
                {
                    const abi::UVDeformRecord& record = *binding->Record;
                    s_Log.Line("  uv row bone %d vertices %d %s", record.BoneID, record.VertexCount,
                               HexFloats(&record.PlaneDistance, 7).c_str());
                }
                ++binding->EyeUVTransformCount;
            }
            return abi::GR_OK;
        }
        abi::Genresult __stdcall Teardown(abi::MaterialSubmitContext*) override
        {
            CountCall("IMaterial::Teardown");
            return abi::GR_OK;
        }
        abi::Genresult __stdcall Submit(abi::MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                        unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                        unsigned long flags) override
        {
            CountCall("IMaterial::Submit");
            // ReplacedMaterial is not logged: the original leaves it uninitialised.
            s_Log.Line("submit %s prim %lu min %lu verts %lu start %lu indices %lu flags %lx ctx vb %lu fvf %lx base %lu ib %lu bias %lu src %s idx %s",
                       m_Name.c_str(), primType, start, count, ibStart, indexSpan, flags,
                       (unsigned long)(uintptr_t)context->VertexListing->VertexBuffer, context->VertexListing->Fvf,
                       context->VertexListing->BaseVertex, (unsigned long)(uintptr_t)context->IndexScratch->IndexBuffer,
                       context->IndexScratch->Bias, context->SourceVertices != nullptr ? "set" : "null",
                       context->Indices != nullptr ? "set" : "null");
            return abi::GR_OK;
        }
        const char* __thiscall ClassName() override
        {
            CountCall("IMaterial::ClassName");
            return m_ClassName.c_str();
        }

    private:
        std::string m_Name;
        std::string m_ClassName;
    };

    class FakeMaterialLibrary : public abi::IMaterialLibrary
    {
    public:
        ~FakeMaterialLibrary()
        {
            for (auto& entry : m_Materials)
            {
                delete entry.second;
            }
        }
        abi::Genresult __stdcall QueryInterface(const char*, void** out) override
        {
            *out = nullptr;
            return abi::GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override { return 1; }
        abi::Genresult __stdcall AddMapRule(int key, const char* pattern, const char* typeName) override
        {
            CountCall("IMaterialLibrary::AddMapRule");
            m_Rules.push_back(Rule{key, pattern, typeName});
            return abi::GR_OK;
        }
        abi::Genresult __stdcall FindMaterialByCRC(const abi::NameKey* query, abi::IMaterial** out) override
        {
            CountCall("IMaterialLibrary::FindMaterialByCRC");
            const std::string name = query->Name != nullptr ? query->Name : "";
            std::map<unsigned long, FakeMaterial*>::iterator found = m_Materials.find(query->CRC);
            if (found == m_Materials.end())
            {
                found = m_Materials.insert(std::make_pair(query->CRC, new FakeMaterial(name, ClassFor(name)))).first;
            }
            *out = found->second;
            return abi::GR_OK;
        }
        std::string RulesText() const
        {
            std::string out;
            for (const Rule& rule : m_Rules)
            {
                out += " " + std::to_string(rule.Key) + ":" + rule.Pattern + "->" + rule.Type;
            }
            return out;
        }

    private:
        struct Rule
        {
            int Key;
            std::string Pattern;
            std::string Type;
        };

        // A name rule "^prefix*" matches names starting with prefix, case ignored.
        std::string ClassFor(const std::string& name) const
        {
            for (const Rule& rule : m_Rules)
            {
                if (rule.Key != abi::MAP_RULE_NAME)
                {
                    continue;
                }
                std::string prefix = rule.Pattern;
                if (!prefix.empty() && prefix[0] == '^')
                {
                    prefix.erase(0, 1);
                }
                while (!prefix.empty() && prefix.back() == '*')
                {
                    prefix.pop_back();
                }
                if (_strnicmp(name.c_str(), prefix.c_str(), prefix.size()) == 0)
                {
                    return rule.Type;
                }
            }
            return "TestMaterial";
        }

        std::vector<Rule> m_Rules;
        std::map<unsigned long, FakeMaterial*> m_Materials;
    };

    class FakeCamera : public abi::ICamera
    {
    public:
        FakeCamera()
        {
            m_View.rotation = IDENTITY_MATRIX;
            m_View.translation = abi::Vector{0.0f, -1.0f, 5.0f};
        }
        abi::Genresult __stdcall QueryInterface(const char*, void** out) override
        {
            *out = nullptr;
            return abi::GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override { return 1; }
        int __stdcall ClassifySphere(const abi::Vector* center, float radius) override
        {
            CountCall("ICamera::ClassifySphere");
            s_Log.Line("classify sphere center %s radius %08x", HexFloats(&center->x, 3).c_str(), FloatBits(radius));
            return abi::SPHERE_INSIDE;
        }
        const abi::Transform* __stdcall GetViewTransform() override
        {
            CountCall("ICamera::GetViewTransform");
            return &m_View;
        }

    private:
        abi::Transform m_View;
    };

    class FakeSystem : public abi::IDAComponent
    {
    public:
        FakeSystem(FakePipeline* pipeline, FakeMaterialLibrary* materials, FakeVertexBuffers* vertexBuffers,
                   FakeIndexBuffers* indexBuffers)
            : m_Pipeline(pipeline), m_Materials(materials), m_VertexBuffers(vertexBuffers), m_IndexBuffers(indexBuffers)
        {
        }
        abi::Genresult __stdcall QueryInterface(const char* iid, void** out) override
        {
            CountCall("system::QueryInterface");
            *out = nullptr;
            if (SameIid(iid, abi::IID_IRenderPipeline8B))
            {
                *out = static_cast<abi::IRenderPipeline*>(m_Pipeline);
            }
            else if (SameIid(iid, abi::IID_IMaterialLibrary))
            {
                *out = static_cast<abi::IMaterialLibrary*>(m_Materials);
            }
            else if (SameIid(iid, abi::IID_IRPVertexBuffer))
            {
                *out = static_cast<abi::IRPVertexBuffer*>(m_VertexBuffers);
            }
            else if (SameIid(iid, abi::IID_IRPIndexBuffer))
            {
                *out = static_cast<abi::IRPIndexBuffer*>(m_IndexBuffers);
            }
            else
            {
                abi::UnexpectedCall((std::string("system::QueryInterface ") + iid).c_str());
                return abi::GR_INTERFACE_UNSUPPORTED;
            }
            return abi::GR_OK;
        }
        unsigned long __stdcall AddRef() override { return 1; }
        unsigned long __stdcall Release() override { return 1; }

    private:
        FakePipeline* m_Pipeline;
        FakeMaterialLibrary* m_Materials;
        FakeVertexBuffers* m_VertexBuffers;
        FakeIndexBuffers* m_IndexBuffers;
    };

    // ------------------------------------------------------------------------------------
    // The test world
    // ------------------------------------------------------------------------------------

    struct World
    {
        abi::ICOManager* Manager = nullptr;
        FakeEngine Engine;
        FakeAnimation Animation;
        FakeChannel Channel;
        FakeRenderer Renderer;
        FakePipeline Pipeline;
        FakeMaterialLibrary Materials;
        FakeVertexBuffers VertexBuffers;
        FakeIndexBuffers IndexBuffers;
        FakeCamera Camera;
        FakeOuter* Outer = nullptr;
        FakeSystem* System = nullptr;
        abi::IDAComponent* Inner = nullptr;
        abi::IDeformable* Deformable = nullptr;
        abi::IEngineComponent* Component = nullptr;
    };

    // Creates the Deformable component as EngBase does (an engine component aggregated by the
    // engine object, with the system container), then initializes it.
    bool CreateComponent(World* world)
    {
        world->Outer = new FakeOuter(&world->Engine);
        world->System = new FakeSystem(&world->Pipeline, &world->Materials, &world->VertexBuffers, &world->IndexBuffers);
        abi::EngineComponentDesc desc = {};
        desc.Size = sizeof(abi::EngineComponentDesc);
        desc.InterfaceName = "Deformable";
        desc.Outer = world->Outer;
        desc.InnerOut = &world->Inner;
        desc.Value = nullptr;
        desc.SystemContainer = world->System;
        void* instance = nullptr;
        const abi::Genresult created = world->Manager->CreateInstance(&desc, &instance);
        s_Log.Line("component create %ld inner %s", created, world->Inner != nullptr ? "set" : "null");
        if (created != abi::GR_OK || world->Inner == nullptr)
        {
            return false;
        }
        void* face = nullptr;
        const abi::Genresult deformable = world->Inner->QueryInterface(abi::IID_IDeformable, &face);
        world->Deformable = static_cast<abi::IDeformable*>(face);
        face = nullptr;
        const abi::Genresult component = world->Inner->QueryInterface(abi::IID_IEngineComponent, &face);
        world->Component = static_cast<abi::IEngineComponent*>(face);
        s_Log.Line("component faces IDeformable %ld (same as created %s) IEngineComponent %ld", deformable,
                   world->Deformable == instance ? "yes" : "no", component);
        if (world->Deformable == nullptr || world->Component == nullptr)
        {
            return false;
        }
        world->Engine.Connect(world->Component, &world->Animation, &world->Channel, &world->Renderer);
        const int initialized = world->Component->Initialize();
        s_Log.Line("component initialize %d map rules%s", initialized, world->Materials.RulesText().c_str());
        return initialized == abi::GR_OK;
    }

    // One character of one part, the .dfm at path, with up to 8 LODs.
    struct Character
    {
        void* Instance = nullptr;
        abi::DeformLODDesc Lods[8] = {};
        abi::DeformPartDesc Part = {};
        abi::DeformPartTable Table = {};
    };

    abi::Genresult CreateCharacter(World* world, Character* character, const std::string& path)
    {
        character->Part.LODCount = 8;
        character->Part.LODs = character->Lods;
        character->Part.Path = path.c_str();
        character->Part.Flags = 0;
        character->Part.LODLimit = 8;
        character->Table.Count = 1;
        character->Table.Entries = &character->Part;
        world->Engine.ForgetBones();
        return world->Deformable->Create(&character->Instance, &character->Table, nullptr, nullptr, nullptr);
    }

    // ------------------------------------------------------------------------------------
    // ik
    // ------------------------------------------------------------------------------------

    // The chain: a base instance (the aim's RootPart) and four joints below it. Each case
    // takes its own ids from CHAIN_BASE + case * CHAIN_STRIDE and the earlier chains are
    // removed, so that SolveDlsAlt's read one past its joint array, which finds whatever the
    // heap block held before, never meets a joint the engine knows.
    const abi::InstanceIndex CHAIN_BASE = 0x7a3c0000;
    const abi::InstanceIndex CHAIN_STRIDE = 0x10;
    const int MAX_CHAIN = 4;
    const int IK_STEPS = 6;

    struct IkCase
    {
        const char* Name;
        int JointCount;
        bool SphereAxis;   // sphere joints with a nonzero ChildPos: SolveDlsAlt
        unsigned long Flags;
        int LockedJoint;   // chain index of a locked joint, or -1
        float Damping;
    };

    const IkCase IK_CASES[] = {
        {"dls_position", 3, false, abi::IK_AIM_TARGET_IS_POINT | abi::IK_AIM_POSITION_TARGET, -1, 0.3f},
        {"dls_position_orientation", 3, false,
         abi::IK_AIM_TARGET_IS_POINT | abi::IK_AIM_POSITION_TARGET | abi::IK_AIM_ORIENTATION_TARGET, -1, 0.3f},
        {"dls_position_no_clamp", 4, false, abi::IK_AIM_TARGET_IS_POINT | abi::IK_AIM_POSITION_TARGET | abi::IK_AIM_NO_CLAMP,
         -1, 0.5f},
        {"dls_position_locked", 3, false, abi::IK_AIM_TARGET_IS_POINT | abi::IK_AIM_POSITION_TARGET, 1, 0.3f},
        {"alt_position", 4, true, abi::IK_AIM_TARGET_IS_POINT | abi::IK_AIM_POSITION_TARGET, -1, 0.3f},
        {"alt_position_orientation", 3, true,
         abi::IK_AIM_TARGET_IS_POINT | abi::IK_AIM_POSITION_TARGET | abi::IK_AIM_ORIENTATION_TARGET, -1, 0.3f},
        {"alt_orientation", 3, true, abi::IK_AIM_ORIENTATION_TARGET, -1, 0.3f},
        {"single_look_z", 1, false, abi::IK_AIM_AXIS_Z, -1, 0.3f},
        {"single_point_x", 1, false, abi::IK_AIM_TARGET_IS_POINT | abi::IK_AIM_AXIS_X, -1, 0.3f},
        {"single_orientation", 1, false, abi::IK_AIM_ORIENTATION_TARGET, -1, 0.3f},
        // Last, so that the scratch poses the cases above leave behind stay as they were.
        {"dls_position_locked_first", 3, false, abi::IK_AIM_TARGET_IS_POINT | abi::IK_AIM_POSITION_TARGET, 0, 0.3f},
    };

    // The aim descriptor with its trailing locked joint ids.
    struct AimRequest
    {
        abi::DeformAimDesc Desc;
        int Locks[2];
    };
    static_assert(offsetof(AimRequest, Locks) == sizeof(abi::DeformAimDesc), "locks follow the descriptor");

    void ResetChain(FakeEngine* engine, const IkCase& ikCase, abi::InstanceIndex base)
    {
        engine->RemoveInstancesFrom(CHAIN_BASE);
        static const abi::Vector PARENT_POS[MAX_CHAIN] = {
            {0.0f, 0.5f, 0.0f}, {0.4f, 0.0f, 0.0f}, {0.35f, 0.0f, 0.05f}, {0.25f, 0.0f, 0.0f}};
        // 0.1 rad about Z, 0.2 rad about Y, 0.3 rad about X, identity.
        static const abi::Quaternion START_QUAT[MAX_CHAIN] = {
            {0.99875026f, 0.0f, 0.0f, 0.04997917f},
            {0.99500417f, 0.0f, 0.09983342f, 0.0f},
            {0.98877108f, 0.14943813f, 0.0f, 0.0f},
            {1.0f, 0.0f, 0.0f, 0.0f}};
        const abi::Quaternion identity = {1.0f, 0.0f, 0.0f, 0.0f};
        engine->AddInstance(base, abi::INVALID_INSTANCE_INDEX, nullptr, identity, abi::Vector{0.0f, 1.0f, 0.0f});
        for (int index = 0; index < MAX_CHAIN; ++index)
        {
            abi::EngineJointBlock joint = {};
            joint.Type = abi::JOINT_TYPE_SPHERE;
            joint.ParentPos = PARENT_POS[index];
            joint.ChildPos = ikCase.SphereAxis ? abi::Vector{0.0f, 0.0f, 0.1f} : abi::Vector{0.0f, 0.0f, 0.0f};
            joint.Orient = IDENTITY_MATRIX;
            joint.RollMin = -0.6f;
            joint.RollMax = 0.6f;
            joint.YawMin = -0.6f;
            joint.YawMax = 0.6f;
            joint.PitchMin = -0.6f;
            joint.PitchMax = 0.6f;
            engine->AddInstance(base + 1 + index, base + index, &joint, START_QUAT[index], abi::Vector{});
        }
    }

    void LogChainPose(FakeEngine* engine, abi::InstanceIndex base, int jointCount)
    {
        for (int index = 0; index < jointCount; ++index)
        {
            FakeInstance* record = engine->Update(base + 1 + index);
            s_Log.Line("  pose j%d pos %s rot %s", index + 1, HexFloats(&record->WorldPos.x, 3).c_str(),
                       HexFloats(&record->WorldRot.e[0][0], 9).c_str());
        }
    }

    // The solver the first Apply of a step ran, told by its first engine calls after Apply's
    // own GetInstanceRelative: SolveSingleJoint asks the parent first; SolveDls reads each
    // joint's relative block right after its parameters, SolveDlsAlt does not.
    const char* SolverOf(const std::vector<std::string>& trace)
    {
        if (trace.size() < 2 || trace[0] != "IEngine::GetInstanceRelative")
        {
            return "none";
        }
        if (trace[1] == "IEngine::GetInstanceParent")
        {
            return "SolveSingleJoint";
        }
        for (size_t index = 1; index + 1 < trace.size(); ++index)
        {
            if (trace[index] == "IEngine::GetJointParams")
            {
                return trace[index + 1] == "IEngine::GetInstanceRelative" ? "SolveDls" : "SolveDlsAlt";
            }
        }
        return "unknown";
    }

    // One mixer tick: each joint channel's owner, in chain order; the answer becomes the
    // joint's parameters at once.
    void IkStep(World* world, abi::InstanceIndex base, const std::vector<unsigned long>& keys, int step,
                const char* label)
    {
        const std::map<std::string, int> before = s_Calls;
        for (size_t index = 0; index < keys.size(); ++index)
        {
            FakeChannelRecord& channel = world->Channel.Channel(keys[index]);
            float sampled[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            s_Trace.clear();
            s_Tracing = index == 0;
            const int result = channel.Owner->Apply(sampled, keys[index], &channel.Binding, (float)step * 0.05f);
            s_Tracing = false;
            if (index == 0)
            {
                s_Log.Line("%s %d solver %s", label, step, SolverOf(s_Trace));
            }
            world->Engine.SetJointQuat(channel.Binding.Instance, sampled);
            s_Log.Line("%s %d joint j%d apply %d quat %s", label, step, (int)(channel.Binding.Instance - base), result,
                       HexFloats(sampled, 4).c_str());
        }
        s_Log.Line("  engine calls %s", CountsText(s_Calls, before).c_str());
        LogChainPose(&world->Engine, base, (int)keys.size());
    }

    int RunIk(World* world, const std::string& dfmPath)
    {
        s_Log.Line("group ik character");
        Character character;
        const abi::Genresult created = CreateCharacter(world, &character, dfmPath);
        s_Log.Line("character create %ld lods %d bones %d", created, character.Part.LODCount,
                   (int)world->Engine.Bones().size());
        if (created != abi::GR_OK)
        {
            return 1;
        }
        int firstBone = -1;
        world->Deformable->GetFirstBone(character.Instance, &firstBone);
        s_Log.Line("first bone is the skeleton root: %s", firstBone == world->Engine.SkeletonRoot() ? "yes" : "no");

        static abi::Vector targetPos = {0.55f, 1.6f, 0.35f};
        static abi::Vector targetDir = {0.3f, 0.2f, 0.93f};
        // 90 degrees about Y.
        static abi::Matrix targetOrient = {{{0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}}};

        for (size_t caseIndex = 0; caseIndex < sizeof(IK_CASES) / sizeof(IK_CASES[0]); ++caseIndex)
        {
            const IkCase& ikCase = IK_CASES[caseIndex];
            const abi::InstanceIndex base = CHAIN_BASE + (abi::InstanceIndex)caseIndex * CHAIN_STRIDE;
            s_Log.Line("group ik %s", ikCase.Name);
            ResetChain(&world->Engine, ikCase, base);
            s_Log.Line("chain joints %d sphere-axis %d flags %lx locked %d damping %08x", ikCase.JointCount,
                       ikCase.SphereAxis ? 1 : 0, ikCase.Flags, ikCase.LockedJoint, FloatBits(ikCase.Damping));
            LogChainPose(&world->Engine, base, ikCase.JointCount);

            AimRequest request = {};
            request.Desc.Name = ikCase.Name;
            request.Desc.RootPart = base;
            request.Desc.EndPart = base + ikCase.JointCount;
            request.Desc.Flags = ikCase.Flags;
            const bool pointTarget = ikCase.JointCount > 1 || (ikCase.Flags & abi::IK_AIM_TARGET_IS_POINT) != 0;
            request.Desc.TargetPos = pointTarget ? &targetPos : &targetDir;
            request.Desc.TargetOrient = &targetOrient;
            request.Desc.Damping = ikCase.Damping;
            if (ikCase.LockedJoint >= 0)
            {
                request.Desc.LockCount = 1;
                request.Locks[0] = base + 1 + ikCase.LockedJoint;
            }

            void* node = nullptr;
            const std::map<std::string, int> before = s_Calls;
            const abi::Genresult started = world->Deformable->StartAim(character.Instance, &node, &request.Desc, 0.25f);
            s_Log.Line("start aim %ld node %s", started, node == nullptr ? "null" : (node == (void*)-1 ? "invalid" : "set"));
            s_Log.Line("  engine calls %s", CountsText(s_Calls, before).c_str());
            if (started != abi::GR_OK)
            {
                continue;
            }
            const std::vector<unsigned long> keys = world->Channel.TakeCreated();
            for (size_t index = 0; index < keys.size(); ++index)
            {
                const FakeChannelRecord& channel = world->Channel.Channel(keys[index]);
                const abi::ChannelPlayHeader& header = channel.Header;
                s_Log.Line("channel %d type %lu kind %lu joint j%d mixer is root %s play %s loop %lx transform %s",
                           (int)index, channel.Type, channel.Binding.Kind, (int)(channel.Binding.Instance - base),
                           channel.MixerKey == world->Engine.SkeletonRoot() ? "yes" : "no",
                           HexFloats(&header.StartTime, 1).c_str(), header.LoopFlags,
                           header.PlayTransform != nullptr ? "set" : "null");
                s_Log.Line("  header %s", HexFloats(&header.Rate, 4).c_str());
            }
            int listCount = -1;
            world->Deformable->GetListCount(character.Instance, &listCount);
            s_Log.Line("list count %d", listCount);

            for (int step = 0; step < IK_STEPS; ++step)
            {
                IkStep(world, base, keys, step, "step");
            }
            const abi::Genresult stopped = world->Deformable->StopAim(character.Instance, node);
            s_Log.Line("stop aim %ld", stopped);
            IkStep(world, base, keys, IK_STEPS, "stopped");
            const std::map<std::string, int> beforeSweep = s_Calls;
            world->Deformable->GetListCount(character.Instance, &listCount);
            s_Log.Line("list count after stop %d", listCount);
            s_Log.Line("  calls %s", CountsText(s_Calls, beforeSweep).c_str());
        }

        s_Log.Line("group ik teardown");
        const abi::Genresult destroyed = world->Deformable->Destroy(character.Instance);
        s_Log.Line("character destroy %ld", destroyed);
        return 0;
    }

    // ------------------------------------------------------------------------------------
    // dfm
    // ------------------------------------------------------------------------------------

    // The UV_bone_id row count of each "Mesh*" node, in the order ConnectParts loads them.
    std::vector<int> CountUVRows(World* world, const std::string& path)
    {
        std::vector<int> rows;
        abi::FileSystemDesc desc;
        InitFileSystemDesc(&desc, path.c_str());
        abi::IFileSystem* root = nullptr;
        if (world->Manager->CreateInstance(&desc, reinterpret_cast<void**>(&root)) < 0 || root == nullptr)
        {
            return rows;
        }
        root->OpenNode("MultiLevel");
        WIN32_FIND_DATAA findData;
        const int finder = root->FindFirst("Mesh*", &findData);
        if (finder != -1)
        {
            do
            {
                abi::FileSystemDesc meshDesc;
                InitFileSystemDesc(&meshDesc, findData.cFileName);
                meshDesc.FindHandle = (unsigned long)finder;
                abi::IFileSystem* mesh = nullptr;
                int count = 0;
                if (root->CreateInstance(&meshDesc, reinterpret_cast<void**>(&mesh)) >= 0 && mesh != nullptr)
                {
                    if (mesh->OpenNode("Geometry") != 0)
                    {
                        abi::FileSystemDesc nodeDesc;
                        InitFileSystemDesc(&nodeDesc, "UV_bone_id");
                        const int handle = mesh->OpenByDesc(&nodeDesc);
                        if (handle != -1)
                        {
                            count = (int)(mesh->GetSize((unsigned long)handle, nullptr) >> 2);
                            mesh->CloseFile((unsigned long)handle);
                        }
                    }
                    mesh->Release();
                }
                rows.push_back(count);
            } while (root->FindNext((unsigned long)finder, &findData) != 0);
            root->FindClose((unsigned long)finder);
        }
        root->Release();
        return rows;
    }

    // Before the first draw the original returns an uninitialised sphere centre: centreDefined
    // false logs the radius only.
    void LogMeshState(World* world, void* instance, bool centreDefined)
    {
        unsigned int stats[9] = {};
        const abi::Genresult statResult = world->Deformable->GetMeshStats(instance, stats);
        s_Log.Line("mesh stats %ld: %s", statResult, HexWords(stats, 9).c_str());
        float radius = 0.0f;
        abi::Vector center = {0.0f, 0.0f, 0.0f};
        const abi::Genresult sphereResult = world->Deformable->GetBoundSphere(instance, &radius, &center);
        if (centreDefined)
            s_Log.Line("bound sphere %ld: radius %08x center %s", sphereResult, FloatBits(radius), HexFloats(&center.x, 3).c_str());
        else
            s_Log.Line("bound sphere %ld: radius %08x", sphereResult, FloatBits(radius));
    }

    void LogBuffers(World* world, const char* label)
    {
        FakeBuffer* vertices = world->VertexBuffers.Last();
        if (vertices != nullptr && vertices->Stride != 0)
        {
            const unsigned int count = vertices->CopyCount;
            s_Log.Line("%s vertex stream %u x %u hash %016llx", label, count, vertices->Stride,
                       Fnv1a64(vertices->Bytes.data(), (size_t)count * vertices->Stride));
            for (unsigned int vertex = 0; vertex < 3 && vertex < count; ++vertex)
            {
                s_Log.Line("  out %u %s", vertex,
                           HexFloats(reinterpret_cast<const float*>(vertices->Bytes.data() + (size_t)vertex * vertices->Stride),
                                     (int)(vertices->Stride / 4)).c_str());
            }
        }
        FakeBuffer* indices = world->IndexBuffers.Last();
        if (indices != nullptr)
        {
            const unsigned int count = indices->LockCount;
            const unsigned short* values = reinterpret_cast<const unsigned short*>(indices->Bytes.data());
            std::string first;
            for (unsigned int index = 0; index < 12 && index < count; ++index)
            {
                first += (index == 0 ? "" : ",") + std::to_string(values[index]);
            }
            s_Log.Line("%s index stream %u hash %016llx first %s", label, count, Fnv1a64(values, (size_t)count * 2),
                       first.c_str());
        }
    }

    // Identity local transforms for every bone; posed: a fixed rotation and offset for the bones
    // after the root, each marked through JointChanged.
    void PoseBones(World* world, bool posed)
    {
        const std::vector<abi::InstanceIndex>& bones = world->Engine.Bones();
        int changed = 0;
        for (size_t index = 0; index < bones.size(); ++index)
        {
            abi::IEngineInstance* callbacks = world->Engine.Callbacks(bones[index]);
            if (callbacks == nullptr)
            {
                continue;
            }
            abi::Transform transform;
            transform.rotation = IDENTITY_MATRIX;
            transform.translation = abi::Vector{0.0f, 0.0f, 0.0f};
            if (posed && index != 0)
            {
                // 3-4-5 rotations: about Y for odd bones, about X for even ones.
                const float c = 0.8f;
                const float s = 0.6f;
                if ((index & 1) != 0)
                {
                    transform.rotation = abi::Matrix{{{c, 0.0f, s}, {0.0f, 1.0f, 0.0f}, {-s, 0.0f, c}}};
                }
                else
                {
                    transform.rotation = abi::Matrix{{{1.0f, 0.0f, 0.0f}, {0.0f, c, -s}, {0.0f, s, c}}};
                }
                transform.translation = abi::Vector{0.015625f * (float)index, 0.03125f, -0.0078125f * (float)index};
            }
            callbacks->SetTransform(bones[index], transform);
            if (posed && index != 0 && callbacks->JointChanged(bones[index]))
            {
                ++changed;
            }
        }
        if (posed)
        {
            s_Log.Line("posed %d bones, %d reported by JointChanged", (int)bones.size() - 1, changed);
        }
    }

    void DrawOnce(World* world, void* instance, int lod, float dt, const char* label)
    {
        int lodIDs[1] = {lod};
        world->Deformable->SetLOD(instance, dt, lodIDs);
        int outLOD = -1;
        const abi::Genresult drawn = world->Deformable->Draw(instance, &world->Camera, lodIDs, nullptr, &outLOD, 0);
        s_Log.Line("%s draw %ld out %d", label, drawn, outLOD);
        LogBuffers(world, label);
        LogMeshState(world, instance, true);
    }

    void RunDfmFile(World* world, const std::string& dataRoot, const std::string& relative)
    {
        s_Log.Line("group dfm %s", relative.c_str());
        const std::string path = dataRoot + "\\" + relative;
        if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            s_Log.Line("missing");
            return;
        }
        const std::map<std::string, int> callsBefore = s_Calls;
        const std::map<std::string, int> unexpectedBefore = s_Unexpected;
        world->VertexBuffers.RestartHandles();
        world->IndexBuffers.RestartHandles();
        const std::vector<int> uvRows = CountUVRows(world, path);
        std::string rowsText;
        for (int count : uvRows)
        {
            rowsText += " " + std::to_string(count);
        }
        s_Log.Line("uv rows per mesh:%s", rowsText.c_str());

        Character character;
        world->Engine.SetLogBones(true);
        const abi::Genresult created = CreateCharacter(world, &character, path);
        world->Engine.SetLogBones(false);
        std::string fractions;
        for (int lod = 0; lod < character.Part.LODCount && lod < 8; ++lod)
        {
            fractions += " " + HexFloats(&character.Lods[lod].Fraction, 1);
        }
        s_Log.Line("create %ld lods %d fractions%s bones %d", created, character.Part.LODCount, fractions.c_str(),
                   (int)world->Engine.Bones().size());
        if (created != abi::GR_OK || character.Instance == nullptr)
        {
            return;
        }
        int firstBone = -1;
        world->Deformable->GetFirstBone(character.Instance, &firstBone);
        s_Log.Line("first bone is the skeleton root: %s", firstBone == world->Engine.SkeletonRoot() ? "yes" : "no");
        // A part without meshes has no Meshes[0] for its bound sphere: nothing more to ask.
        if (character.Part.LODCount > 0)
        {
            LogMeshState(world, character.Instance, false);
            for (int lod = 0; lod < character.Part.LODCount; ++lod)
            {
                s_Log.Line("lod %d", lod);
                PoseBones(world, false);
                DrawOnce(world, character.Instance, lod, 0.0f, "rest");
                PoseBones(world, true);
                DrawOnce(world, character.Instance, lod, 0.0625f, "posed");
            }
        }
        else
        {
            s_Log.Line("no meshes");
        }
        const abi::Genresult destroyed = world->Deformable->Destroy(character.Instance);
        s_Log.Line("destroy %ld", destroyed);
        s_Log.Line("calls %s", CountsText(s_Calls, callsBefore).c_str());
        s_Log.Line("unexpected %s", CountsText(s_Unexpected, unexpectedBefore).c_str());
    }

    // Characters whose Create must fail: the result, whether an instance came back, and the
    // engine instances still alive afterwards compared with before (0: nothing leaked).
    void RunFailureCase(World* world, const char* name, abi::DeformPartDesc* parts, int count)
    {
        const std::map<std::string, int> callsBefore = s_Calls;
        const std::map<std::string, int> unexpectedBefore = s_Unexpected;
        const int aliveBefore = world->Engine.AliveCount();
        abi::DeformPartTable table = {};
        table.Count = count;
        table.Entries = parts;
        world->Engine.ForgetBones();
        void* instance = nullptr;
        const abi::Genresult created = world->Deformable->Create(&instance, &table, nullptr, nullptr, nullptr);
        s_Log.Line("%s: create %ld instance %s bones created %d alive after %d", name, created,
                   instance != nullptr ? "set" : "null", (int)world->Engine.Bones().size(),
                   world->Engine.AliveCount() - aliveBefore);
        if (instance != nullptr)
        {
            world->Deformable->Destroy(instance);
        }
        s_Log.Line("calls %s", CountsText(s_Calls, callsBefore).c_str());
        s_Log.Line("unexpected %s", CountsText(s_Unexpected, unexpectedBefore).c_str());
    }

    void RunFailures(World* world, const std::string& dataRoot)
    {
        s_Log.Line("group dfm failures");
        const std::string good = dataRoot + "\\CHARACTERS\\BODIES\\benchmarkmalebody.dfm";
        const std::string missing = dataRoot + "\\CHARACTERS\\BODIES\\no_such_part.dfm";
        abi::DeformLODDesc lods[2][8] = {};
        abi::DeformPartDesc parts[2] = {};
        for (int index = 0; index < 2; ++index)
        {
            parts[index].LODCount = 8;
            parts[index].LODs = lods[index];
            parts[index].Flags = 0;
            parts[index].LODLimit = 8;
        }

        parts[0].Path = missing.c_str();
        RunFailureCase(world, "file missing", parts, 1);

        parts[0].Path = good.c_str();
        parts[0].LODCount = 0;
        RunFailureCase(world, "no meshes", parts, 1);

        parts[0].LODCount = 8;
        parts[1].Path = missing.c_str();
        RunFailureCase(world, "second part missing", parts, 2);
    }

    // Every .dfm below folder, as paths relative to root, sorted without case.
    void FindDfmFiles(const std::string& root, const std::string& relative, std::vector<std::string>* out)
    {
        const std::string folder = relative.empty() ? root : root + "\\" + relative;
        WIN32_FIND_DATAA findData;
        HANDLE find = FindFirstFileA((folder + "\\*").c_str(), &findData);
        if (find == INVALID_HANDLE_VALUE)
        {
            return;
        }
        do
        {
            const std::string name = findData.cFileName;
            if (name == "." || name == "..")
            {
                continue;
            }
            const std::string child = relative.empty() ? name : relative + "\\" + name;
            if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            {
                FindDfmFiles(root, child, out);
            }
            else if (name.size() > 4 && _stricmp(name.c_str() + name.size() - 4, ".dfm") == 0)
            {
                out->push_back(child);
            }
        } while (FindNextFileA(find, &findData) != 0);
        FindClose(find);
    }

    std::string Lower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](char c) { return (char)tolower((unsigned char)c); });
        return text;
    }

    int RunDfm(World* world, const std::string& dataRoot, const std::vector<std::string>& targets)
    {
        std::vector<std::string> files;
        for (const std::string& target : targets)
        {
            const std::string full = dataRoot + "\\" + target;
            const DWORD attributes = GetFileAttributesA(full.c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            {
                FindDfmFiles(dataRoot, target == "." ? std::string() : target, &files);
            }
            else
            {
                files.push_back(target);
            }
        }
        std::sort(files.begin(), files.end(), [](const std::string& a, const std::string& b) { return Lower(a) < Lower(b); });
        for (const std::string& file : files)
        {
            RunDfmFile(world, dataRoot, file);
        }
        RunFailures(world, dataRoot);
        return 0;
    }

    std::string FullPath(const std::string& path)
    {
        char buffer[MAX_PATH * 2];
        const DWORD length = GetFullPathNameA(path.c_str(), (DWORD)sizeof(buffer), buffer, nullptr);
        std::string full = length != 0 && length < sizeof(buffer) ? std::string(buffer, length) : path;
        while (!full.empty() && (full.back() == '\\' || full.back() == '/'))
        {
            full.pop_back();
        }
        return full;
    }
} // namespace

int abi::UnexpectedCall(const char* name)
{
    ++s_Unexpected[name];
    return 0;
}

int main(int argc, char** argv)
{
    std::string binFolder;
    std::string dataRoot;
    std::string outPath;
    std::string mode;
    std::vector<std::string> targets;
    for (int index = 1; index < argc; ++index)
    {
        const std::string arg = argv[index];
        if (arg == "--bin" && index + 1 < argc)
        {
            binFolder = FullPath(argv[++index]);
        }
        else if (arg == "--data" && index + 1 < argc)
        {
            dataRoot = FullPath(argv[++index]);
        }
        else if (arg == "--out" && index + 1 < argc)
        {
            outPath = argv[++index];
        }
        else if (mode.empty())
        {
            mode = arg;
        }
        else
        {
            targets.push_back(arg);
        }
    }
    if (binFolder.empty() || dataRoot.empty() || (mode != "ik" && mode != "dfm"))
    {
        std::fprintf(stderr, "usage: deform_test --bin <folder> --data <DATA> [--out <log>] ik [<dfm>] | dfm [<path>...]\n");
        return 2;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    if (!outPath.empty() && !s_Log.Open(outPath.c_str()))
    {
        std::fprintf(stderr, "cannot write %s\n", outPath.c_str());
        return 2;
    }
    FdumpLog() = &s_Log;
    FdumpFolders().push_back(std::make_pair(binFolder, std::string("<bin>")));
    FdumpFolders().push_back(std::make_pair(dataRoot, std::string("<data>")));

    World world;
    std::string error;
    world.Manager = StartDacom(binFolder, {"ReadFile.dll", "x86math.dll", "Deformable2.dll"}, &error);
    if (world.Manager == nullptr)
    {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 2;
    }
    SetClientFpuMode();
    s_Log.Line("group %s start", mode.c_str());
    int status = 0;
    if (!CreateComponent(&world))
    {
        status = 1;
    }
    else if (mode == "ik")
    {
        const std::string dfm = targets.empty() ? std::string("CHARACTERS\\BODIES\\benchmarkmalebody.dfm") : targets[0];
        status = RunIk(&world, dataRoot + "\\" + dfm);
    }
    else
    {
        if (targets.empty())
        {
            targets.push_back(".");
        }
        status = RunDfm(&world, dataRoot, targets);
    }
    s_Log.Line("group %s end", mode.c_str());
    s_Log.Line("unexpected calls %s", CountsText(s_Unexpected, {}).c_str());
    s_Log.Line("status %d", status);
    s_Log.Close();
    std::printf("hash %s lines %llu\n", s_Log.Digest().c_str(), s_Log.LineCount());
    std::fflush(stdout);
    // The module and its fakes stay as they are: the process ends here.
    ExitProcess((UINT)status);
}
