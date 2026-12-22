// The animation mixer: linked leaf, blend and overlay nodes that evaluate channel values for a
// playback.
//
// Retail: EngBase.dll, Src\EngBase\Anim\AnimComponent.cpp.

#include "X86Math/X86Math.h"
#include "Decomp/BitCast.h"
#include "EngBaseInternal.h"

#include <cmath>
#include <cstring>
#include <new>
#include <vector>

// Types and helpers local to this file.
namespace
{
static_assert(sizeof(Quaternion) == 4 * sizeof(float), "quaternion transport is four floats");
static_assert(sizeof(Matrix) == 9 * sizeof(float), "matrix transport is nine floats");

// Pi / 255, with 3.14159 for pi.
const double MIXER_EASE_STEP = 0x1.93B352540C735p-7;

constexpr int MIXER_EASE_COUNT = 256;
constexpr int MIXER_EASE_LAST = MIXER_EASE_COUNT - 1;

float s_MixerEaseTable[MIXER_EASE_COUNT];
bool s_MixerEaseReady = false;

long MixerFtol(double value)
{
    return (long)((long long)value);
}


// Built at the first call. The index must be below MIXER_EASE_COUNT.
// Retail: 0x0661d050
float MixerEase(long index)
{
    if (s_MixerEaseReady)
        return s_MixerEaseTable[index];

    long step = 0;
    while (step < MIXER_EASE_COUNT)
    {
        s_MixerEaseTable[step] = (float)((1.0 - std::cos((double)step * MIXER_EASE_STEP)) * 0.5);
        step += 1;
    }
    s_MixerEaseReady = true;
    return s_MixerEaseTable[index];
}

// Retail: 0x0661d510
void MixerSlerpQuat(float* out, const float* a, const float* b, float t)
{
    Quaternion localB;
    Quaternion localA;
    std::memcpy(&localB, b, sizeof(localB));
    std::memcpy(&localA, a, sizeof(localA));
    Quaternion result = BlendQuaternions(localA, localB, t);
    std::memcpy(out, &result, sizeof(result));
}

// Calls the function for every overlay in the list of an object channel.
template<typename FunctionType>
void ForEachObjectOverlay(MixerDescMap* inner, CTypedChannel* typed, FunctionType function)
{
    if (typed->BindOut.Kind != BIND_KIND_OBJECT)
        return;
    MixerDescMap::iterator entry = inner->find(*typed->BindDesc());
    if (entry == inner->end())
        return;
    for (CMixerNode* node = entry->second.Head; node != nullptr; node = node->Next)
    {
        if (node->Type == CMixerNode::OVERLAY_NODE)
            function(static_cast<CMixerOverlay*>(node));
    }
}

// Tells the channel of a leaf that it has left the mixer.
void MixerMarkDropped(CMixerNode* node)
{
    if (node->Type == CMixerNode::LEAF_NODE)
        static_cast<CMixerLeaf*>(node)->Typed->PlayFlags |= CHANNEL_STATE_AT_END;
}
} // namespace

void MixerList::Append(CMixerNode* node)
{
    CMixerNode* tail = Tail;
    Tail = node;
    if (tail == nullptr)
        Head = node;
    else
        tail->Next = node;
    node->Next = nullptr;
    node->Prev = tail;
    Count += 1;
}

// Without where the node becomes the tail.
void MixerList::InsertBefore(CMixerNode* where, CMixerNode* node)
{
    CMixerNode* before = nullptr;
    if (where == nullptr)
    {
        before = Tail;
        Tail = node;
    }
    else
    {
        before = where->Prev;
        where->Prev = node;
    }
    if (before == nullptr)
        Head = node;
    else
        before->Next = node;
    node->Next = where;
    node->Prev = before;
    Count += 1;
}

// Retail: 0x0661d0b0
void MixerStack::Push(CMixerNode* node)
{
    m_Nodes.push_back(node);
}

// Null when the stack is empty.
// Retail: 0x0661d0d0
CMixerNode* MixerStack::Pop()
{
    if (m_Nodes.empty())
        return nullptr;
    CMixerNode* const node = m_Nodes.back();
    m_Nodes.pop_back();
    return node;
}

// Retail: 0x0661d0f0
void MixerStack::Evaluate(float* out)
{
    CMixerNode* node = Pop();
    if (node == nullptr)
        return;
    node->Evaluate(out, this);
}

// Retail: 0x0661d110
bool CMixerLeaf::Tick(float dt)
{
    return Typed->Tick(dt) == 1;
}

// Retail: 0x0661d120
void CMixerLeaf::Evaluate(float* out, MixerStack* stack)
{
    (void)stack;
    Typed->CopySampled(out);
}

// Retail: 0x06616410
Vector* CMixerLeaf::SampleDisplacement(Vector* out, float dt)
{
    Typed->Step(out, dt);
    return out;
}

// Retail: 0x0661d130
bool CMixerBlend::Tick(float dt)
{
    const double sum = (double)dt + (double)Time;
    Time = (float)sum;
    return sum >= (double)Duration;
}

// The newer input is on top of the stack, but the older one is evaluated first. If one of them is a
// leaf, its channel interpolates the values.
// Retail: 0x0661d160
void CMixerBlend::Evaluate(float* out, MixerStack* stack)
{
    CMixerNode* right = stack->Pop();
    CMixerNode* left = stack->Pop();
    float leftValue[MIX_KIND_POS_QUAT];
    float rightValue[MIX_KIND_POS_QUAT];
    left->Evaluate(leftValue, stack);
    right->Evaluate(rightValue, stack);

    // A blend without a duration shows only the newer value.
    long weightIndex = MIXER_EASE_LAST;
    if (Duration > 0.0f)
    {
        weightIndex = MixerFtol(std::floor((double)InvDuration * (double)Time * (double)MIXER_EASE_LAST));
    }
    const float weight = MixerEase(weightIndex);

    CMixerNode* leaf = nullptr;
    if (right->Type == CMixerNode::LEAF_NODE)
        leaf = right;
    else if (left->Type == CMixerNode::LEAF_NODE)
        leaf = left;

    if (leaf != nullptr)
    {
        CTypedChannel* typed = static_cast<CMixerLeaf*>(leaf)->Typed;
        typed->InterpolatePose(out, leftValue, rightValue, (double)weight);
        if ((Flags & MIXER_FLAG_POSE) != 0)
            ApplyPoseCurve(out, typed->LoopFlags);
        return;
    }

    if (left->Type != CMixerNode::OVERLAY_NODE || right->Type != CMixerNode::OVERLAY_NODE)
        return;
    BlendOverlays(out, static_cast<const CMixerOverlay*>(left),
                  static_cast<const CMixerOverlay*>(right), weight);
}

// Replaces the position in out by the pose curve. With one of the LOOP_FLAG_POSE_AXIS bits, that
// axis keeps its interpolated value.
void CMixerBlend::ApplyPoseCurve(float* out, unsigned long axis) const
{
    float kept = 0.0f;
    if ((axis & LOOP_FLAG_POSE_AXIS_X) != 0)
        kept = out[0];
    else if ((axis & LOOP_FLAG_POSE_AXIS_Y) != 0)
        kept = out[1];
    else if ((axis & LOOP_FLAG_POSE_AXIS_Z) != 0)
        kept = out[2];

    const double inv = (double)InvDuration;
    const double now = (double)Time;
    const double ctrl0 = (double)PoseCtrl.x * 0.5;
    const double ctrl1 = (double)PoseCtrl.y * 0.5;
    const float ctrl2 = (float)((double)PoseCtrl.z * 0.5);
    const float ctrl0Inv = (float)(ctrl0 * inv);
    const double ctrl1Inv = ctrl1 * inv;
    const double ctrl2InvNow = (double)ctrl2 * inv * now;
    const float term0 = (float)((double)ctrl0Inv * now);
    const float term1 = (float)(ctrl1Inv * now);
    const double rate0 = (double)term0 + PoseRate.x;
    const float rate1 = (float)((double)term1 + PoseRate.y);
    const float rate2 = (float)(ctrl2InvNow + PoseRate.z);
    const double pos0 = rate0 * now;
    const double pos1 = (double)rate1 * now;
    const float pos2 = (float)((double)rate2 * now);
    out[0] = (float)(pos0 + PoseStart.x);
    out[1] = (float)(pos1 + PoseStart.y);
    out[2] = (float)((double)pos2 + PoseStart.z);

    if ((axis & LOOP_FLAG_POSE_AXIS_X) != 0)
        out[0] = kept;
    else if ((axis & LOOP_FLAG_POSE_AXIS_Y) != 0)
        out[1] = kept;
    else if ((axis & LOOP_FLAG_POSE_AXIS_Z) != 0)
        out[2] = kept;
}

// The left overlay's number of values decides the kind of blend.
void CMixerBlend::BlendOverlays(float* out, const CMixerOverlay* leftOverlay,
                                const CMixerOverlay* rightOverlay, float weight)
{
    const double w = (double)weight;
    switch (leftOverlay->GetCount())
    {
    case MIX_KIND_SCALAR:
        out[0] = (float)(
            ((double)(rightOverlay->GetValues()[0]) - leftOverlay->GetValues()[0]) * w +
            leftOverlay->GetValues()[0]);
        break;
    case MIX_KIND_VEC3:
    {
        float lerped[3];
        unsigned long index = 0;
        while (index < 3)
        {
            lerped[index] = (float)(
                ((double)(rightOverlay->GetValues()[index]) - leftOverlay->GetValues()[index]) *
                    w +
                leftOverlay->GetValues()[index]);
            index += 1;
        }
        out[0] = lerped[0];
        out[1] = lerped[1];
        out[2] = lerped[2];
        break;
    }
    case MIX_KIND_QUAT:
        MixerSlerpQuat(out, leftOverlay->GetValues(), rightOverlay->GetValues(), weight);
        break;
    case MIX_KIND_POS_QUAT:
        MixerBlendPosQuat(out, leftOverlay->GetValues(), rightOverlay->GetValues(), weight);
        break;
    default:                                                     // no blend for other numbers of values
        break;
    }
}

// Retail: 0x066156d0
Vector* CMixerBlend::SampleDisplacement(Vector* out, float dt)
{
    Prev->SampleDisplacement(out, dt);
    return out;
}

void CMixerBlend::SetPoseCurve(const Vector* rate, const Vector& predicted)
{
    PoseRate = *rate;

    const double inv = (double)InvDuration;
    PoseRate.x = (float)(inv * PoseRate.x);
    PoseRate.y = (float)(inv * PoseRate.y);
    PoseRate.z = (float)(inv * PoseRate.z);
    const float scaled1 = (float)((double)predicted.y * inv);
    const float scaled2 = (float)((double)predicted.z * inv);
    PoseCtrl.x = (float)((double)predicted.x * inv - PoseRate.x);
    PoseCtrl.y = (float)((double)scaled1 - PoseRate.y);
    PoseCtrl.z = (float)((double)scaled2 - PoseRate.z);
}

// Stores the target's current joint parameters or pose.
// Retail: 0x0661d5b0
CMixerOverlay::CMixerOverlay(const ChannelBinding* desc)
    : CMixerNode(OVERLAY_NODE)
{
    if (desc->Kind == BIND_KIND_JOINT)
    {
        const EngineJointBlock* relative = g_AnimEngine->GetInstanceRelative(desc->Instance);
        if (relative != nullptr)
        {
            m_Count = JointStateOf(relative->Type).Count;
            g_AnimEngine->GetJointParams(desc->Instance, 0, m_Values);
        }
        else
        {
            // An instance without a parent has no joint parameters.
            m_Count = 0;
        }
        return;
    }
    if (desc->Kind == BIND_KIND_OBJECT)
    {
        m_Count = MIX_KIND_POS_QUAT;
        const Vector* position = g_AnimEngine->GetInstancePosition(desc->Instance);
        m_Values[0] = position->x;
        m_Values[1] = position->y;
        m_Values[2] = position->z;
        const Matrix* orientation = g_AnimEngine->GetInstanceOrientation(desc->Instance);
        Quaternion const quat = MatrixToQuaternion(*orientation);
        m_Values[3] = quat.w;
        m_Values[4] = quat.x;
        m_Values[5] = quat.y;
        m_Values[6] = quat.z;
        return;
    }
    m_Count = 0;
}

// Retail: 0x0661d700
bool CMixerOverlay::Tick(float dt)
{
    (void)dt;
    return false;
}

// Retail: 0x0661d710
void CMixerOverlay::Evaluate(float* out, MixerStack* stack)
{
    (void)stack;
    if (m_Count != 0)
        std::memcpy(out, m_Values, m_Count * sizeof(float));
}

// Retail: 0x06612170
Vector* CMixerOverlay::SampleDisplacement(Vector* out, float dt)
{
    (void)dt;
    *out = {0.0f, 0.0f, 0.0f};
    return out;
}

// Retail: 0x06612b20
bool AnimBindLess::operator()(const ChannelBinding& left, const ChannelBinding& right) const
{
    if (left.Kind != right.Kind)
        return (long)left.Kind < (long)right.Kind;
    if (left.Kind == BIND_KIND_JOINT || left.Kind == BIND_KIND_OBJECT)
        return left.Instance < right.Instance;
    if (left.Kind == BIND_KIND_ROOT)
        return (size_t)left.Sink < (size_t)right.Sink;
    return false;
}

// Retail: 0x06617220
void MixerList::Unlink(CMixerNode* node)
{
    if (node->Prev == nullptr)
        Head = node->Next;
    else
        node->Prev->Next = node->Next;
    if (node->Next == nullptr)
        Tail = node->Prev;
    else
        node->Next->Prev = node->Prev;
    Count -= 1;
}

// Retail: 0x06617260
void MixerList::Remove(CMixerNode* node)
{
    Unlink(node);
    delete node;
}

// Retail: 0x066172c0
void MixerList::FreeList()
{
    CMixerNode* node = Head;
    while (Count != 0)
    {
        CMixerNode* next = node->Next;
        Remove(node);
        node = next;
    }
}

// Removes the blend, what it faded from and, with outerFlag, what it faded to. An earlier blend is
// dissolved in the same way.
// Retail: 0x066156f0
void MixerList::UnlinkParentBlend(CMixerNode* node, bool outerFlag)
{
    CMixerNode* inner = node->Prev;
    DropOutgoing(inner->Prev);
    if (outerFlag)
    {
        MixerMarkDropped(inner);
        Remove(inner);
    }
    Remove(node);
}

CMixerLeaf* MixerList::FindLeaf(const CTypedChannel* typed) const
{
    for (CMixerNode* node = Head; node != nullptr; node = node->Next)
    {
        if (node->Type == CMixerNode::LEAF_NODE && static_cast<CMixerLeaf*>(node)->Typed == typed)
            return static_cast<CMixerLeaf*>(node);
    }
    return nullptr;
}

void MixerList::DropOutgoing(CMixerNode* outer)
{
    if (outer->Type == CMixerNode::BLEND_NODE)
    {
        UnlinkParentBlend(outer, true);
        return;
    }
    MixerMarkDropped(outer);
    Remove(outer);
}

// Retail: 0x06614f70
MixerDescMap* CAnimationObject::MixerFindKey(long key)
{
    MixerKeyMap::iterator it = m_Mixers.find(key);
    if (it == m_Mixers.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06614e20
MixerDescMap* CAnimationObject::MixerFindOrAddKey(long key)
{
    return &m_Mixers[key];
}

void CAnimationObject::MixerDestroyAll()
{
    MixerKeyMap::iterator outer = m_Mixers.begin();
    while (outer != m_Mixers.end())
    {
        MixerDescMap::iterator entry = outer->second.begin();
        while (entry != outer->second.end())
        {
            entry->second.FreeList();
            ++entry;
        }
        ++outer;
    }
}

namespace
{
    // With MIXER_FLAG_POSE the leaf before the blend takes over the instance's position. With
    // MIXER_FLAG_DROP_OUTGOING what the blend faded from is removed. Then the blend is removed.
    void FinishBlend(const ChannelBinding* desc, MixerList* list, CMixerBlend* blend)
    {
        if ((blend->Flags & MIXER_FLAG_POSE) != 0)
        {
            CTypedChannel* prevTyped = static_cast<CMixerLeaf*>(blend->Prev)->Typed;
            const Vector* position = g_AnimEngine->GetInstancePosition(desc->Instance);
            prevTyped->SetOverlayPos(position);
        }
        if ((blend->Flags & MIXER_FLAG_DROP_OUTGOING) != 0)
            list->DropOutgoing(blend->Prev->Prev);
        list->Remove(blend);
    }

    // A leaf that a blend still reads stays with its last value; a leaf before other nodes is
    // removed. The only leaf of a list is removed after the evaluation. The last of several leaves
    // blends back to the nodes before it.
    void FinishLeaf(MixerList* list, CMixerLeaf* leaf)
    {
        CMixerNode* next = leaf->Next;
        if (next != nullptr)
        {
            if (next->Type == CMixerNode::BLEND_NODE || (next->Next != nullptr && next->Next->Type == CMixerNode::BLEND_NODE))
                leaf->Typed->ApplyFromArchetype();
            else
                list->Remove(leaf);
            return;
        }
        CMixerNode* before = leaf->Prev;
        if (before == nullptr)
        {
            leaf->Typed->ApplyFromArchetype();
            leaf->Remove = true;
            return;
        }
        CMixerBlend* back = new CMixerBlend(list->BlendDuration, MIXER_FLAG_DROP_OUTGOING);
        leaf->Typed->ApplyFromArchetype();
        list->Unlink(leaf);
        list->InsertBefore(before, leaf);
        list->Append(back);
    }

    void WriteMixedValue(const ChannelBinding* desc, MixerList* list)
    {
        MixerStack stack;
        for (CMixerNode* cursor = list->Head; cursor != nullptr; cursor = cursor->Next)
            stack.Push(cursor);
        if (stack.GetCount() == 0)
            return;

        if (desc->Kind != BIND_KIND_JOINT && desc->Kind != BIND_KIND_OBJECT &&
            desc->Kind != BIND_KIND_ROOT)
            FdumpAt(FDUMP_FATAL, __FILE__, __LINE__, "Unknown data type!\n");

        float out[MIX_KIND_POS_QUAT];
        stack.Evaluate(out);

        if (desc->Kind == BIND_KIND_JOINT)
            g_AnimEngine->SetJointParams(desc->Instance, 0, out);
        else if (desc->Kind == BIND_KIND_OBJECT)
        {
            const PosQuatSample pose = BitCast<PosQuatSample>(out);
            g_AnimEngine->SetInstancePosition(desc->Instance, &pose.Pos);
            Matrix mat = QuaternionToMatrix(pose.Quat);
            g_AnimEngine->SetInstanceOrientation(desc->Instance, &mat);
        }
    }
} // namespace

std::vector<CMixerNode*> MixerList::Snapshot() const
{
    std::vector<CMixerNode*> nodes;
    for (CMixerNode* node = Head; node != nullptr; node = node->Next)
        nodes.push_back(node);
    return nodes;
}

void MixerList::RemoveFlagged()
{
    CMixerNode* walk = Head;
    while (walk != nullptr)
    {
        CMixerNode* next = walk->Next;
        if (walk->IsRemove())
            Remove(walk);
        walk = next;
    }
}

// Advances all nodes of the list, finishes blends and leaves that end, writes the mixed value and
// removes the flagged nodes.
// Retail: 0x066152d0
void CAnimationObject::MixerWalkPlayback(const ChannelBinding* desc, MixerList* list, float dt)
{
    // The nodes can change the list while they are advanced, so the loop runs over a copy.
    const std::vector<CMixerNode*> nodes = list->Snapshot();
    for (CMixerNode* node : nodes)
    {
        if (!node->Tick(dt))
            continue;
        if (node->Type == CMixerNode::BLEND_NODE)
            FinishBlend(desc, list, static_cast<CMixerBlend*>(node));
        else if (node->Type == CMixerNode::LEAF_NODE)
            FinishLeaf(list, static_cast<CMixerLeaf*>(node));
    }
    WriteMixedValue(desc, list);
    list->RemoveFlagged();
}

namespace
{
    void ClearList(MixerList* list)
    {
        for (CMixerNode* walk = list->Head; walk != nullptr; walk = walk->Next)
            MixerMarkDropped(walk);
        list->FreeList();
    }

    // Appends the leaf and a blend to it. The blend fades from the last node, or, in an empty
    // list, from an overlay with the target's current value. With a pose axis in flags, an object
    // keeps moving through the blend.
    void AttachBlend(const ChannelBinding* key, MixerList* list, CTypedChannel* typed,
                     float duration, unsigned long flags)
    {
        CMixerNode* anchor = list->Tail;
        if (list->Count == 0)
        {
            flags &= ~LOOP_FLAG_KEEP_OUTGOING;
            CMixerOverlay* overlay = new CMixerOverlay(key);
            list->Append(overlay);
            anchor = overlay;
        }

        CMixerLeaf* leaf = new CMixerLeaf(typed);
        list->Append(leaf);
        const unsigned char blendFlags =
            (flags & LOOP_FLAG_KEEP_OUTGOING) != 0 ? 0 : MIXER_FLAG_DROP_OUTGOING;
        CMixerBlend* blend = new CMixerBlend(duration, blendFlags);
        list->Append(blend);
        list->BlendDuration = duration;

        if (typed->BindOut.Kind != BIND_KIND_OBJECT)
            return;
        if ((flags & (LOOP_FLAG_POSE_AXIS_X | LOOP_FLAG_POSE_AXIS_Y | LOOP_FLAG_POSE_AXIS_Z)) == 0)
            return;

        Vector predicted;
        leaf->SampleDisplacement(&predicted, duration);
        blend->Flags |= MIXER_FLAG_POSE;
        const Vector* start = g_AnimEngine->GetInstancePosition(typed->BindOut.Instance);
        blend->PoseStart = *start;
        Vector anchorOut;
        const Vector* rate = anchor->SampleDisplacement(&anchorOut, duration);
        blend->SetPoseCurve(rate, predicted);
    }
} // namespace

MixerDescMap::iterator CAnimationObject::FindOrAddList(CTypedChannel* typed)
{
    MixerDescMap* inner = MixerFindOrAddKey(typed->MixerKey());
    ChannelBinding* desc = typed->BindDesc();
    MixerDescMap::iterator entry = inner->find(*desc);
    if (entry == inner->end())
    {
        MixerList empty;
        empty.Reset();
        entry = inner->insert(MixerDescMap::value_type(*desc, empty)).first;
    }
    return entry;
}

// A channel is attached only once. Without a duration the new leaf replaces the whole list.
// Retail: 0x06616090
void CAnimationObject::MixerBlendAttach(CTypedChannel* typed, float duration, unsigned long flags)
{
    MixerDescMap::iterator entry = FindOrAddList(typed);
    MixerList* list = &entry->second;
    if (list->FindLeaf(typed) != nullptr)
        return;

    if (duration > 0.0f)
    {
        AttachBlend(&entry->first, list, typed, duration, flags);
        return;
    }
    ClearList(list);
    list->Append(new CMixerLeaf(typed));
}

// A later blend that uses the channel gets an overlay with the current value instead.
// Retail: 0x06615ec0
void CAnimationObject::MixerUnbindTyped(CTypedChannel* typed)
{
    MixerDescMap* inner = MixerFindKey(typed->MixerKey());
    if (inner == nullptr)
        return;
    MixerDescMap::iterator entry = inner->find(*typed->BindDesc());
    if (entry == inner->end())
        return;
    MixerList* list = &entry->second;

    CMixerLeaf* leaf = list->FindLeaf(typed);
    if (leaf != nullptr)
    {
        CMixerNode* after = leaf->Next;
        if (after != nullptr && after->Next != nullptr && after->Next->Type == CMixerNode::BLEND_NODE)
        {
            // A later blend fades from this leaf. The overlay takes its place until that blend
            // ends.
            CMixerOverlay* overlay = new CMixerOverlay(&entry->first);
            list->InsertBefore(leaf->Next, overlay);
            static_cast<CMixerBlend*>(after->Next)->Flags |= MIXER_FLAG_DROP_OUTGOING;
        }
        else if (after != nullptr && after->Type == CMixerNode::BLEND_NODE)
        {
            // The blend after it fades to this leaf.
            CMixerNode* afterNext = after->Next;
            if (afterNext != nullptr && afterNext->Next != nullptr && afterNext->Next->Type == CMixerNode::BLEND_NODE)
            {
                CMixerOverlay* overlay = new CMixerOverlay(&entry->first);
                list->InsertBefore(after->Next, overlay);
            }
            list->DropOutgoing(after->Prev->Prev);
            list->Remove(after);
        }
        list->Remove(leaf);
    }

    if (list->Count == 0)
        inner->erase(entry);
}

// Removes the lists that became empty.
void CAnimationObject::WalkDescMap(MixerDescMap* inner, float dt)
{
    MixerDescMap::iterator entry = inner->begin();
    while (entry != inner->end())
    {
        MixerWalkPlayback(&entry->first, &entry->second, dt);
        if (entry->second.Count == 0)
            entry = inner->erase(entry);
        else
            ++entry;
    }
}

// The key is the root instance of a playback, or the mixer key that IChannel was given. It is not a
// playback id.
// Retail: 0x06616800
void DACOM_API CAnimationObject::MixerWalk(unsigned long keyValue, float dt)
{
    const long key = (long)keyValue;
    if (key == INVALID_INSTANCE_INDEX)
        return;
    MixerDescMap* inner = MixerFindKey(key);
    if (inner == nullptr)
        return;
    WalkDescMap(inner, dt);
    if (inner->empty())
        m_Mixers.erase(key);
}

// Retail: 0x066157f0
unsigned long DACOM_API CAnimationObject::MixerWalkAll(float dt)
{
    // Mixer leaves mark the channels they advance; the loop over the other channels skips those.
    TypedChannelSet::iterator channel = m_Channels.begin();
    while (channel != m_Channels.end())
    {
        (*channel)->PlayFlags &= ~CHANNEL_STATE_TICKED;
        ++channel;
    }

    // Removes empty lists, then roots without lists.
    MixerKeyMap::iterator outer = m_Mixers.begin();
    while (outer != m_Mixers.end())
    {
        WalkDescMap(&outer->second, dt);
        if (outer->second.empty())
            outer = m_Mixers.erase(outer);
        else
            ++outer;
    }

    // A channel outside the mixer that reaches its end stops and leaves its mixer.
    channel = m_Channels.begin();
    while (channel != m_Channels.end())
    {
        CTypedChannel* typed = *channel;
        if ((typed->PlayState & PLAY_STATE_PLAYING) != 0 && (typed->PlayFlags & CHANNEL_STATE_TICKED) == 0)
        {
            if (typed->Tick(dt) == 1)
            {
                typed->StopPlaying();
                MixerUnbindTyped(typed);
            }
        }
        ++channel;
    }
    return 0;
}

// Changes the channels and the overlays of the same objects.
// Retail: 0x06612a70
void AnimPlayback::WriteOverlayPos(const Vector* pos, MixerDescMap* inner)
{
    unsigned long index = 0;
    while (index < this->Typed.size())
    {
        CTypedChannel* typed = this->Typed[index];
        typed->SetOverlayPos(pos);
        ForEachObjectOverlay(inner, typed, [&](CMixerOverlay* overlay) { overlay->SetOverlayPos(pos); });
        index += 1;
    }
}

// Retail: 0x06612b80
void AnimPlayback::WriteOverlayOrient(const Matrix* mat, MixerDescMap* inner)
{
    Quaternion const quat = MatrixToQuaternion(*mat);
    unsigned long index = 0;
    while (index < this->Typed.size())
    {
        CTypedChannel* typed = this->Typed[index];
        typed->SetOverlayExtra(mat);
        ForEachObjectOverlay(inner, typed, [&](CMixerOverlay* overlay) { overlay->SetOverlayQuat(quat); });
        index += 1;
    }
}

// Retail: 0x06612c60
void AnimPlayback::AddOverlayPos(const Vector* delta, MixerDescMap* inner)
{
    unsigned long index = 0;
    while (index < this->Typed.size())
    {
        CTypedChannel* typed = this->Typed[index];
        typed->AddOverlayPos(delta);
        ForEachObjectOverlay(inner, typed, [&](CMixerOverlay* overlay) { overlay->AddOverlayPos(delta); });
        index += 1;
    }
}
