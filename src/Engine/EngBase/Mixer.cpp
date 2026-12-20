// The animation mixer: linked leaf, blend and overlay nodes that evaluate channel values for a
// playback.
//
// Retail: EngBase.dll, Src\EngBase\Anim\AnimComponent.cpp.

#include "X86Math/X86Math.h"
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

// 3.14159 / 255.
const double MIXER_EASE_STEP = 0x1.93B352540C735p-7;

constexpr int MIXER_EASE_COUNT = 256;
constexpr int MIXER_EASE_LAST = MIXER_EASE_COUNT - 1;

// The ease table and its ready byte.
float s_MixerEaseTable[MIXER_EASE_COUNT];
unsigned char s_MixerEaseReady = 0;

// Truncation to a 64-bit integer; returns the low 32 bits.
long MixerFtol(double value)
{
    return (long)((long long)value);
}


// The ease table, built on first use, indexed without a range check.
// Retail: 0x0661d050
float MixerEase(long index)
{
    if (s_MixerEaseReady != 0)
        return s_MixerEaseTable[index];

    long step = 0;
    while (step < MIXER_EASE_COUNT)
    {
        s_MixerEaseTable[step] = (float)((1.0 - std::cos((double)step * MIXER_EASE_STEP)) * 0.5);
        step += 1;
    }
    s_MixerEaseReady = 1;
    return s_MixerEaseTable[index];
}

// Lerp of the positions, then QuatSlerp of the quaternions into a local, copied to the
// output's Quat.
// Retail: 0x0661d460
void MixerBlendPosQuat(float* out, const float* a, const float* b, float t)
{
    PosQuatSample* const outPose = reinterpret_cast<PosQuatSample*>(out);
    const PosQuatSample* const poseA = reinterpret_cast<const PosQuatSample*>(a);
    const PosQuatSample* const poseB = reinterpret_cast<const PosQuatSample*>(b);
    float local[4];
    local[0] = (float)(((double)poseB->Pos.x - poseA->Pos.x) * t + poseA->Pos.x);
    local[1] = (float)(((double)poseB->Pos.y - poseA->Pos.y) * t + poseA->Pos.y);
    local[2] = (float)(((double)poseB->Pos.z - poseA->Pos.z) * t + poseA->Pos.z);
    outPose->Pos = {local[0], local[1], local[2]};
    CI3DMathEngine* math = Acquire3DMathEngine();
    math->QuatSlerp(*reinterpret_cast<Quaternion*>(local),
                    poseA->Quat,
                    poseB->Quat, t);
    outPose->Quat = {local[0], local[1], local[2], local[3]};
}

// Both quaternions go through locals before the slerp.
// Retail: 0x0661d510
void MixerSlerpQuat(float* out, const float* a, const float* b, float t)
{
    Quaternion localB;
    Quaternion localA;
    Quaternion result;
    std::memcpy(&localB, b, sizeof(localB));
    std::memcpy(&localA, a, sizeof(localA));
    CI3DMathEngine* math = Acquire3DMathEngine();
    math->QuatSlerp(result, localA, localB, t);
    std::memcpy(out, &result, sizeof(result));
}

// Call Function on every overlay in the mixer list of an object-bound channel.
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

// Sets CHANNEL_STATE_AT_END in PlayFlags on a leaf that is about to be dropped.
void MixerMarkDropped(CMixerNode* node)
{
    if (node->Type == CMixerNode::LEAF_NODE)
        static_cast<CMixerLeaf*>(node)->Typed->PlayFlags |= CHANNEL_STATE_AT_END;
}
} // namespace

// Tail append, used by MixerBlendAttach and MixerWalkPlayback.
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

// Insert before Where, used by MixerWalkPlayback and MixerUnbindTyped. A null Where makes the
// node the tail.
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

// The stack grows with the list (docs/deviations.md, guards).
// Retail: 0x0661d0b0
void MixerStack::Push(CMixerNode* node)
{
    m_Nodes.push_back(node);
}

// 0 when empty.
// Retail: 0x0661d0d0
CMixerNode* MixerStack::Pop()
{
    if (m_Nodes.empty())
        return nullptr;
    CMixerNode* const node = m_Nodes.back();
    m_Nodes.pop_back();
    return node;
}

// Pop, then the node's Evaluate on this stack.
// Retail: 0x0661d0f0
void MixerStack::Evaluate(float* out)
{
    CMixerNode* node = Pop();
    if (node == nullptr)
        return;
    node->Evaluate(out, this);
}

// ---------------------------------------------------------------------------------------------
// Node methods
// ---------------------------------------------------------------------------------------------

// CTypedChannel::Tick.
// Retail: 0x0661d110
bool CMixerLeaf::Tick(float dt)
{
    return Typed->Tick(dt) == 1;
}

// CTypedChannel::CopySampled. The stack argument is not read.
// Retail: 0x0661d120
void CMixerLeaf::Evaluate(float* out, MixerStack* stack)
{
    (void)stack;
    Typed->CopySampled(out);
}

// CTypedChannel::UpdateDeltaRate.
// Retail: 0x06616400
void CMixerLeaf::UpdateDeltaRate(float dt)
{
    Typed->UpdateDeltaRate(dt);
}

// CTypedChannel::Step.
// Retail: 0x06616410
Vector* CMixerLeaf::SampleDisplacement(Vector* out, float dt)
{
    Typed->Step(out, dt);
    return out;
}

// The unrounded sum is compared; "less" and unordered answer 0, so only
// Sum >= Duration answers 1.
// Retail: 0x0661d130
bool CMixerBlend::Tick(float dt)
{
    const double sum = (double)dt + (double)Time;
    Time = (float)sum;
    return sum >= (double)Duration;
}

// Pop the newer input first but evaluate the older one first. If either input is a
// leaf, its channel interpolates the two values.
// Retail: 0x0661d160
void CMixerBlend::Evaluate(float* out, MixerStack* stack)
{
    CMixerNode* right = stack->Pop();
    CMixerNode* left = stack->Pop();
    float leftValue[MIX_KIND_POS_QUAT];
    float rightValue[MIX_KIND_POS_QUAT];
    left->Evaluate(leftValue, stack);
    right->Evaluate(rightValue, stack);

    // "Equal", "less" and unordered all keep 0xFF; only Duration > 0 computes an index.
    long weightIndex = MIXER_EASE_LAST;
    if (Duration > 0.0f)
    {
        weightIndex = MixerFtol(std::floor((double)InvDuration * (double)Time * (double)MIXER_EASE_LAST));
    }
    const float weight = MixerEase(weightIndex);

    // The right-hand node if it is a leaf, else the left-hand one if that is.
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

    // Two overlays, switched on the left one's value count.
    if (left->Type != CMixerNode::OVERLAY_NODE || right->Type != CMixerNode::OVERLAY_NODE)
        return;
    BlendOverlays(out, static_cast<const CMixerOverlay*>(left),
                  static_cast<const CMixerOverlay*>(right), weight);
}

// Replaces the position in Out by the pose curve at Time. One axis of the interpolated result
// survives, picked by the channel's LoopFlags bits 3/4/5.
void CMixerBlend::ApplyPoseCurve(float* out, unsigned long axis) const
{
    float kept = 0.0f;
    if ((axis & LOOP_FLAG_POSE_AXIS_X) != 0)
        kept = out[0];
    else if ((axis & LOOP_FLAG_POSE_AXIS_Y) != 0)
        kept = out[1];
    else if ((axis & LOOP_FLAG_POSE_AXIS_Z) != 0)
        kept = out[2];

    // The float/double split keeps the rounding points: float locals are rounded to
    // float, double ones stay in double.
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

    // Put the kept axis back. With none of the three bits set it is discarded.
    if ((axis & LOOP_FLAG_POSE_AXIS_X) != 0)
        out[0] = kept;
    else if ((axis & LOOP_FLAG_POSE_AXIS_Y) != 0)
        out[1] = kept;
    else if ((axis & LOOP_FLAG_POSE_AXIS_Z) != 0)
        out[2] = kept;
}

// Blends two overlays by Weight, switched on the left one's value count.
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
    default:                                                     // 2, 5, 6 and out of range
        break;
    }
}

// Empty.
// Retail: 0x0661ad30
void CMixerBlend::UpdateDeltaRate(float dt)
{
    (void)dt;
}

// Forwards to the predecessor.
// Retail: 0x066156d0
Vector* CMixerBlend::SampleDisplacement(Vector* out, float dt)
{
    Prev->SampleDisplacement(out, dt);
    return out;
}

// Convert the two displacements to a starting velocity and a change in velocity.
void CMixerBlend::SetPoseCurve(const Vector* rate, const Vector& predicted)
{
    PoseRate = *rate;

    // scaled1 and scaled2 are rounded to float; component 0 stays in double.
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

// Capture the joint parameters or object pose to use as a fixed blend input.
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
            // A detached instance has no joint parameters to copy during a blend.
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
        CI3DMathEngine* math = Acquire3DMathEngine();
        Quaternion quat;
        math->MatrixToQuaternion(quat,
                                 *orientation);
        m_Values[3] = quat.w;
        m_Values[4] = quat.x;
        m_Values[5] = quat.y;
        m_Values[6] = quat.z;
        return;
    }
    m_Count = 0;
}

// Returns 0.
// Retail: 0x0661d700
bool CMixerOverlay::Tick(float dt)
{
    (void)dt;
    return false;
}

// Copies m_Count floats from m_Values.
// Retail: 0x0661d710
void CMixerOverlay::Evaluate(float* out, MixerStack* stack)
{
    (void)stack;
    if (m_Count != 0)
        std::memcpy(out, m_Values, m_Count * sizeof(float));
}

// Empty.
// Retail: 0x0661ad30
void CMixerOverlay::UpdateDeltaRate(float dt)
{
    (void)dt;
}

// Zero three floats.
// Retail: 0x06612170
Vector* CMixerOverlay::SampleDisplacement(Vector* out, float dt)
{
    (void)dt;
    *out = {0.0f, 0.0f, 0.0f};
    return out;
}

// Kind and Instance compare signed, Sink unsigned.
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

// ---------------------------------------------------------------------------------------------
// List primitives
// ---------------------------------------------------------------------------------------------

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

// The head is read once, then each successor is taken before its node goes.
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

// Drop the blend, what it was fading from and, with OuterFlag, what it was fading
// to. A blend two back is unwound the same way, recursively.
// Retail: 0x066156f0
void MixerList::UnlinkParentBlend(CMixerNode* node, unsigned char outerFlag)
{
    CMixerNode* inner = node->Prev;
    DropOutgoing(inner->Prev);
    if (outerFlag != 0)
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
        UnlinkParentBlend(outer, 1);
        return;
    }
    MixerMarkDropped(outer);
    Remove(outer);
}

// ---------------------------------------------------------------------------------------------
// Maps
// ---------------------------------------------------------------------------------------------

// lower_bound on the signed key plus the equality check; null on a miss.
// Retail: 0x06614f70
MixerDescMap* CAnimationObject::MixerFindKey(long key)
{
    MixerKeyMap::iterator it = m_Mixers.find(key);
    if (it == m_Mixers.end())
        return nullptr;
    return &it->second;
}

// Find-or-insert, returns the inner map.
// Retail: 0x06614e20
MixerDescMap* CAnimationObject::MixerFindOrAddKey(long key)
{
    return &m_Mixers[key];
}

// Every mixer list is freed; the map itself goes with the object.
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

// The parts of MixerWalkPlayback.
namespace
{
    // A finished blend: with MIXER_FLAG_POSE the leaf before it takes the instance's position as
    // its overlay; with MIXER_FLAG_DROP_OUTGOING what it faded from goes; then the blend goes.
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

    // A finished leaf. One that a blend still reads applies its archetype value and stays;
    // one followed by other nodes goes. The tail leaf alone in the list is flagged for
    // removal after the evaluation; a tail leaf after other nodes gets a blend back to them.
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
            leaf->Remove = 1;
            return;
        }
        // A blend back from this leaf to what precedes it.
        CMixerBlend* back = new CMixerBlend(list->BlendDuration, MIXER_FLAG_DROP_OUTGOING);
        leaf->Typed->ApplyFromArchetype();
        list->Unlink(leaf);
        list->InsertBefore(before, leaf);
        list->Append(back);
    }

    // Evaluates the list head to tail and writes the result to the joint or the object.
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
            const PosQuatSample* const pose = reinterpret_cast<const PosQuatSample*>(out);
            g_AnimEngine->SetInstancePosition(desc->Instance, &pose->Pos);
            Matrix mat;
            CI3DMathEngine* math = Acquire3DMathEngine();
            math->QuaternionToMatrix(mat,
                                     pose->Quat);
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

// Ticks every node of one bind key's list, finishes the blends and leaves that complete, writes
// the mixed value and drops the flagged nodes.
// Retail: 0x066152d0
void CAnimationObject::MixerWalkPlayback(const ChannelBinding* desc, MixerList* list, float dt)
{
    // The ticks may restructure the list, so they run over a copy of its nodes.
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

// The parts of MixerBlendAttach.
namespace
{
    // Every node is marked as dropped, then the list is freed.
    void ClearList(MixerList* list)
    {
        for (CMixerNode* walk = list->Head; walk != nullptr; walk = walk->Next)
            MixerMarkDropped(walk);
        list->FreeList();
    }

    // Appends the leaf and a blend to it over Duration. The blend fades from the list's tail,
    // or from an overlay of the target's current value when the list is empty. Object
    // bindings with a pose axis in Flags carry the instance's position through the blend.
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

// The list of the channel's binding under its mixer key, created empty when missing.
MixerDescMap::iterator CAnimationObject::FindOrAddList(CTypedChannel* typed)
{
    MixerDescMap* inner = MixerFindOrAddKey(typed->MixerKey());
    ChannelBinding* desc = typed->BindDesc();
    MixerDescMap::iterator entry = inner->find(*desc);
    if (entry == inner->end())
    {
        // The list's BlendDuration starts at 0.
        MixerList empty;
        empty.Reset();
        entry = inner->insert(MixerDescMap::value_type(*desc, empty)).first;
    }
    return entry;
}

// Attach a channel once per target. A positive duration blends from the previous
// value. Otherwise the new leaf replaces the list.
// Retail: 0x06616090
void CAnimationObject::MixerBlendAttach(CTypedChannel* typed, float duration, unsigned long flags)
{
    MixerDescMap::iterator entry = FindOrAddList(typed);
    MixerList* list = &entry->second;
    if (list->FindLeaf(typed) != nullptr)
        return;

    // "Equal", "less" and unordered skip the blend; only Duration > 0 blends.
    if (duration > 0.0f)
    {
        AttachBlend(&entry->first, list, typed, duration, flags);
        return;
    }
    ClearList(list);
    list->Append(new CMixerLeaf(typed));
}

// Remove a channel while preserving the pose needed by any later blend.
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
            // The leaf is what a later blend fades FROM. Freeze its value in an overlay where
            // the leaf was and let that blend drop the overlay when done.
            CMixerOverlay* overlay = new CMixerOverlay(&entry->first);
            list->InsertBefore(leaf->Next, overlay);
            if (overlay->Next != nullptr)
                static_cast<CMixerBlend*>(overlay->Next->Next)->Flags |= MIXER_FLAG_DROP_OUTGOING;
        }
        else if (after != nullptr && after->Type == CMixerNode::BLEND_NODE)
        {
            // The leaf is what After fades TO.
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

// MixerWalkPlayback on every list of one bind key; lists that emptied are erased.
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

// Walk every mixer list under one bind key -- a playback's root, or the cookie an IChannel
// caller bound with. Not a playback id.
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

// Every mixer list, then every playing channel no mixer leaf ticked.
// Retail: 0x066157f0
unsigned long DACOM_API CAnimationObject::MixerWalkAll(float dt)
{
    // Mixer leaves mark the channels they tick. The standalone pass skips these channels.
    TypedChannelSet::iterator channel = m_Channels.begin();
    while (channel != m_Channels.end())
    {
        (*channel)->PlayFlags &= ~CHANNEL_STATE_TICKED;
        ++channel;
    }

    // Walk every list; drop lists that emptied, then roots with no lists left.
    MixerKeyMap::iterator outer = m_Mixers.begin();
    while (outer != m_Mixers.end())
    {
        WalkDescMap(&outer->second, dt);
        if (outer->second.empty())
            outer = m_Mixers.erase(outer);
        else
            ++outer;
    }

    // Tick every playing channel no mixer leaf ticked; a channel that runs out stops playing
    // and leaves its mixer.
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

// Set the position on the channels and on every matching object overlay.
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

// The orientation goes to the channels as the matrix it came in as and to the
// overlays as a quaternion, converted once up front.
// Retail: 0x06612b80
void AnimPlayback::WriteOverlayOrient(const Matrix* mat, MixerDescMap* inner)
{
    CI3DMathEngine* math = Acquire3DMathEngine();
    Quaternion quat;
    math->MatrixToQuaternion(quat,
                             *mat);
    unsigned long index = 0;
    while (index < this->Typed.size())
    {
        CTypedChannel* typed = this->Typed[index];
        typed->SetOverlayExtra(mat);
        ForEachObjectOverlay(inner, typed, [&](CMixerOverlay* overlay) { overlay->SetOverlayQuat(quat); });
        index += 1;
    }
}

// Offset both the channels and the saved poses of their object overlays.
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
