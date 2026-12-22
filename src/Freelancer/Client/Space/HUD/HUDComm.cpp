// The comm window: two voice channels, the second one without a window, and the queues of
// incoming messages.
//
// Retail: freelancer.exe, Client\Space\HUD_Comm.cpp and Client\space\radio.h.

#include "HUDComm.h"

#include "GameFlow/CharacterInfoDB.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Graphics/EngineCharacter.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Fonts/FontString.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "HUDTarget.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Core/PerfOptions.h"
#include "Space/PlayerBehavior.h"
#include "Common/Audio/SoundConfig.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Common/Audio/Voice.h"
#include "Interface/WinFactory.h"
#include "Common/Graphics/OpenGL.h"

#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Constants.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "SoundManager/SoundManager.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "Decomp/BitCast.h"

#include "Math/VectorX87.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <list>
#include <string>

CommInbox g_CommInboxPlayer;
CommInbox g_CommInboxOther;
CommDuck g_CommDuck = {0.0f, 0.0f, -1.0f, 0};

// Helpers local to this file.
namespace
{
    CHUD_Receiver* s_HUDCommInstance = nullptr;

    // The window is hidden while the nav map is open, and in multiplayer the server does not hear
    // of the end of a message.
    bool s_ShowWindowOnNavMap = false;
    bool s_ReportCompleteInMultiplayer = false;
    // The noise is moved by a random multiple of this in the texture.
    float s_StaticUvStep = 0.00390625f;

    const DecompExtended::Key COMM_WINDOW_KEYS[] = {
        DecompExtended::Bool("Comm", "show_window_on_nav_map", &s_ShowWindowOnNavMap, false,
                           DecompExtended::SIDE_CLIENT,
                           "The comm window stays visible while the nav map is open; false hides "
                           "it there."),
        DecompExtended::Bool("Comm", "report_complete_in_multiplayer",
                           &s_ReportCompleteInMultiplayer, false, DecompExtended::SIDE_CLIENT,
                           "The client tells a multiplayer server when a comm line finishes or "
                           "is cancelled, as it always does in single player; mission scripts "
                           "that wait for Cnd_CommComplete need it in multiplayer."),
        DecompExtended::Float("Comm", "static_noise_step", &s_StaticUvStep, 0.00390625f,
                            DecompExtended::SIDE_CLIENT, "texture coordinates",
                            "Step of the random offset of the static noise texture in the comm "
                            "window; each frame shifts the texture by 0 to 255 steps "
                            "horizontally and 0 to 252 vertically.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_CommWindowKeysRegistration(COMM_WINDOW_KEYS);

    CHudfactory<CHUD_Receiver> s_HUDReceiverFactory("Receiver");

    // A resource string of 0x100 characters holds at most 128 numbers. Freelancer 1.1 has room
    // for 16 and no test.
    int const COMM_PERMUTATION_SLOTS = 0x80;

    int const NO_VOICE_PRIORITY = -100;
    // Bits of one random number for the offsets of the noise.
    int const STATIC_U_MASK = 0xff;
    int const STATIC_V_SHIFT = 4;
    int const STATIC_V_MASK = 0xfc;
    // Larger than any distance to the head.
    float const RECEIVER_LIGHT_RADIUS = 1.0e9f;

    float const LINE_RETRY_SECONDS = 3.0f;
    float const ADVANCE_STEP = 0.2f;
    float const APPEARANCE_WARM_UP = 0.1f;
    float const CORNER_OPEN_RATE = 2.5f;
    float const HALF = 0.5f;
    float const FRAME_INSET = 0.105f;
    float const FRAME_SIZE = 0.207f;
    float const PORTRAIT_U1 = 1.0f;
    float const PORTRAIT_V1 = 1.0f;
    float const PORTRAIT_Z = -30.0f;
    float const PORTRAIT_HALF = 3.0f;
    unsigned char const STATIC_BRIGHTNESS = 0xff;
    float const PAN_PITCH_LIMIT = 0.1745329350233078f;
    float const PAN_MIN_DISTANCE = 0.1f;
    float const PAN_RANGE_SCALE = 1.0f / 180.0f;
    float const PAN_FLOOR_SCALE = 0.01f;
    float const PAN_SCALE = 100.0f;

    // IsPlayerShipID of PlayerSpawn.h is a different test.
    bool IsPlayerObjRwID(unsigned objectID)
    {
        IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
        {
            return false;
        }
        return player->GetID() == objectID;
    }

    // Null when the object is not in space or has no equipment.
    CObject* CommObjectOf(unsigned objectID)
    {
        CClientGameobj* const gameobj = ClientObjDB_FindObject(objectID, ANY_GAMEOBJ_KIND);
        if (gameobj == nullptr)
        {
            return nullptr;
        }
        CBase const* const base = static_cast<IObjInspectImpl*>(gameobj);
        CObject* const object = base->Cobject();
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        {
            return nullptr;
        }
        return object;
    }

    CSimple* SimpleOfWatchable(CWatchable const* watched)
    {
        if (watched == nullptr)
        {
            return nullptr;
        }
        return CSimple::FromSelfWatchable(watched);
    }

    CWatchable const* WatchableOf(CObject* object)
    {
        if (object == nullptr)
        {
            return nullptr;
        }
        return &static_cast<CSimple*>(object)->GetSelfWatchable();
    }

    // The caption without a text. More than 16 texts count as 16.
    unsigned LastTextID(CommMessage const* msg)
    {
        if (msg->TextCount == 0)
            return msg->CaptionIDs;
        int const slots = (int)(sizeof(msg->TextIDs) / sizeof(msg->TextIDs[0]));
        int const last = (msg->TextCount < slots) ? msg->TextCount - 1 : slots - 1;
        return msg->TextIDs[last];
    }

    // A CVoiceMsg is a sound archetype of its own.
    bool PlayVoiceMsgArch(CVoiceMsg* msg, SoundPlayKey const* playKey, ISoundSource** outSource)
    {
        ISoundSource* handle = nullptr;
        bool const ok = PlayClientSoundArch(msg, playKey, &handle, false);
        *outSource = handle;
        return ok;
    }

    void PushCommDuck()
    {
        PushClientSoundDucking();
        if (g_CommDuck.RefCount == 0)
        {
            g_CommDuck.TargetDB = GetClientCommDuckDownBy();
            g_CommDuck.FadeRemaining = GetClientCommDuckDownTime();
        }
        ++g_CommDuck.RefCount;
    }

    CObject* ObjectOfSimple(CSimple* simple)
    {
        return simple;
    }

    // Reads numbers with blanks or commas between them. Without a string the lines play in their
    // order. Returns the count.
    int ReadPlayOrder(CommMessage const* msg, int* outPermutation)
    {
        if (msg->PermutationIDs == 0)
        {
            if (msg->TextCount > 1)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: No permutation for comm, playing %d messages in order\n",
                      __FILE__, __LINE__, msg->TextCount);
            }
            for (int index = 0; index < msg->TextCount; ++index)
            {
                outPermutation[index] = index;
            }
            return msg->TextCount;
        }

        wchar_t orderText[0x100];
        if (GetIDsStringWWithRawFallback(msg->PermutationIDs, orderText, _countof(orderText)) == 0)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Error loading resource string %d\n", __FILE__, __LINE__, msg->PermutationIDs);
            return 0;
        }
        int permutationCount = 0;
        wchar_t* scan = orderText;
        for (;;)
        {
            while (*scan == L' ' || *scan == L'\t' || *scan == L',')
            {
                ++scan;
            }
            wchar_t* end = nullptr;
            long const value = wcstol(scan, &end, 10);
            // Not a number.
            if (!(end > scan))
            {
                break;
            }
            outPermutation[permutationCount] = (int)value;
            ++permutationCount;
            scan = end;
        }
        return permutationCount;
    }

    // Null when the light cannot be enabled.
    CEngineLight* CreatePortraitLight()
    {
        CEngineLight* const newLight = new CEngineLight(LIGHT_NONE);
        newLight->SetType(LIGHT_POINT, false);
        Vector const lightPos = {0.23f, 0.31f, -0.92f};
        newLight->SetPosition(&lightPos);
        unsigned char const lightColour[3] = {0x80, 0x80, 0x80};
        newLight->SetColorBytes(lightColour);
        newLight->SetRadius(RECEIVER_LIGHT_RADIUS);
        if (!newLight->Enable())
        {
            delete newLight;
            return nullptr;
        }
        return newLight;
    }

    // Takes one of the four animation slots of the body. -1 when none is free or the name is
    // empty. The caller then leaves the script out.
    int AssignScriptSlot(EngineCharacterBody* body, char const* scriptName)
    {
        Transform root;
        body->GetRootTransform(&root);
        body->SetRootTransform(root);
        if (scriptName[0] == 0)
        {
            return -1;
        }
        for (int index = 0; index < 4; ++index)
        {
            if (body->GetAnimID(index) == -1)
            {
                body->SetAnimName(index, scriptName);
                return index;
            }
        }
        return -1;
    }

    void AppendCaptionLine(unsigned ids, int& lineCount)
    {
        wchar_t idsText[0x100];
        if (GetIDsStringWWithRawFallback(ids, idsText, _countof(idsText)) == 0)
        {
            idsText[0] = 0;
        }
        if (lineCount > 0)
        {
            wcscat(g_NNTextScratchB, L"\n");
        }
        wcscat(g_NNTextScratchB, idsText);
        ++lineCount;
    }
} // namespace

// Retail: 0x004cdc30
CommMessage::CommMessage()
    : Sender(0),
      Receiver(0),
      VoiceID(0),
      CaptionIDs(0),
      TextCount(1),
      PermutationIDs(0),
      Attenuation(0.0f),
      Linger(0.0f),
      Result(CommResult::SUCCESS)
{
    memset(&SenderCostume, 0, sizeof(SenderCostume));
    memset(TextIDs, 0, sizeof(TextIDs));
}

CommInbox::CommInbox() : Count(0)
{
}

// Retail: 0x004ce810
void CommMessage::CopyFrom(CommMessage const* from)
{
    Sender = from->Sender;
    Receiver = from->Receiver;
    SenderCostume.CopyFrom(&from->SenderCostume);
    VoiceID = from->VoiceID;
    CaptionIDs = from->CaptionIDs;
    for (int index = 0; index < CommMessage::TEXT_CAPACITY; ++index)
    {
        TextIDs[index] = from->TextIDs[index];
    }
    TextCount = from->TextCount;
    PermutationIDs = from->PermutationIDs;
    Attenuation = from->Attenuation;
    Linger = from->Linger;
    Result = from->Result;
}

// Retail: 0x004cde50
bool CommInbox::Peek(CommMessage* out) const
{
    if (Count == 0)
    {
        return false;
    }
    out->CopyFrom(&Records[0]);
    return true;
}

// Retail: 0x004cdc60
bool CommInbox::Pop(CommMessage* out)
{
    if (Count == 0)
    {
        return false;
    }
    out->CopyFrom(&Records[0]);
    for (unsigned index = 1; index < Count; ++index)
    {
        Records[index - 1].CopyFrom(&Records[index]);
    }
    --Count;
    return true;
}

// Messages from and to the player's ship have a queue of their own.
// Retail: 0x0053bfb0
void ClientSendComm(unsigned, unsigned sender, unsigned receiver, unsigned voiceID,
                    Costume const& senderCostume, unsigned captionIDs, unsigned const* textIDs,
                    int textCount, unsigned permutationIDs, float linger, bool)
{
    CommMessage record;
    record.Sender = sender;
    record.Receiver = receiver;
    // The accessories are cut to the slots of the record.
    record.SenderCostume.CopyFrom(&senderCostume);
    record.VoiceID = voiceID;
    record.CaptionIDs = captionIDs;
    if (textCount > 0)
    {
        memcpy(record.TextIDs, textIDs, (size_t)textCount * sizeof(unsigned));
    }
    record.TextCount = textCount;
    record.PermutationIDs = permutationIDs;
    record.Linger = linger;

    CommInbox* inbox = &g_CommInboxOther;
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr && (player->GetID() == sender ||
                              player->GetID() == receiver))
    {
        inbox = &g_CommInboxPlayer;
    }

    if (inbox->Count >= COMM_INBOX_CAPACITY)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "inbox overflow - too many comm messages");
        return;
    }
    CommMessage* const slot = &inbox->Records[inbox->Count];
    ++inbox->Count;
    slot->Sender = record.Sender;
    slot->Receiver = record.Receiver;
    slot->SenderCostume.CopyFrom(&record.SenderCostume);
    slot->VoiceID = record.VoiceID;
    slot->CaptionIDs = record.CaptionIDs;
    for (int index = 0; index < CommMessage::TEXT_CAPACITY; ++index)
    {
        slot->TextIDs[index] = record.TextIDs[index];
    }
    slot->TextCount = record.TextCount;
    slot->PermutationIDs = record.PermutationIDs;
    slot->Attenuation = record.Attenuation;
    slot->Linger = record.Linger;
    slot->Result = record.Result;
}

// Retail: 0x004ca670
void CommDuck::Release()
{
    --RefCount;
    if (RefCount == 0)
    {
        TargetDB = 0.0f;
        FadeRemaining = GetClientCommDuckUpTime();
    }
}

CommVoice::CommVoice() : m_Cursor(0)
{
    ResetState();
}

// Retail: 0x004ca800
CommVoice::~CommVoice()
{
    StopStatic();
    StopLines();
    DropDucking();
}

// Retail: 0x004ca910
void CommVoice::ResetState()
{
    if (m_Speaker.Target() != nullptr)
    {
        m_Speaker.Set(nullptr);
    }
    m_Static = nullptr;
    m_Timer = 0.0f;
    m_Ducking = false;
    m_Attenuation = 0.0f;
    m_DuckDB = 0.0f;
    m_WatchSpeaker = true;
    m_Positional = true;
}

void CommVoice::StopStatic()
{
    if (m_Static != nullptr)
    {
        m_Static->Stop();
        m_Static->Release();
        m_Static = nullptr;
    }
}

// Retail: 0x004caae0
void CommVoice::StopLines()
{
    for (CommLine& line : m_Lines)
    {
        if (line.Msg != nullptr && line.Acquired)
        {
            line.Msg->Release();
            line.Acquired = false;
        }
        if (line.Source != nullptr)
        {
            line.Source->Stop();
            line.Source->Release();
            line.Source = nullptr;
        }
    }
    m_Lines.clear();
}

void CommVoice::DropDucking()
{
    if (m_Ducking)
    {
        PopClientSoundDucking();
        g_CommDuck.Release();
        m_Ducking = false;
    }
}

// Retail: 0x004cbb40
void CommVoice::StopVoice()
{
    StopStatic();
    StopLines();
    DropDucking();
    ResetState();
}

// outLastMsgID gets the last line that is played. The server hears it at the end of the message.
// Retail: 0x004cae10
void CommVoice::Play(CommMessage const* msg, bool staticSound, bool duck, bool positionalArg,
                      unsigned* outSender, unsigned* outReceiver, unsigned* outLastMsgID)
{
    *outSender = 0;
    *outReceiver = 0;
    *outLastMsgID = 0;
    m_Attenuation = msg->Attenuation;
    m_Positional = positionalArg;
    CVoiceProfile* const profile = LookupClientVoice(msg->VoiceID);
    StopLines();

    int permutation[COMM_PERMUTATION_SLOTS];
    int const permutationCount = ReadPlayOrder(msg, permutation);

    unsigned lastMsgID = 0;
    for (int index = 0; index < msg->TextCount; ++index)
    {
        if (index >= permutationCount)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Comm message index %d is >= permutation size %d, "
                  "skipping message part\n",
                  __FILE__, __LINE__, index, permutationCount);
            continue;
        }
        int const part = permutation[index];
        // part can also be negative.
        if (part >= msg->TextCount)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Ignoring comm sequence permutation index %d which is >= "
                  "message count %d\n",
                  __FILE__, __LINE__, part, msg->TextCount);
            continue;
        }
        unsigned const msgID = msg->TextIDs[part];
        CVoiceMsg* const voiceMsg = profile->FindMessage(msgID);
        if (voiceMsg == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid MSG id (%u) for voice profile (%s)\n",
                  __FILE__, __LINE__, msgID, profile->GetName());
            continue;
        }
        CommLine line;
        line.Msg = voiceMsg;
        line.Acquired = false;
        line.Source = nullptr;
        m_Lines.push_back(line);
        lastMsgID = msgID;
    }

    if (m_Lines.empty())
    {
        return;
    }

    *outSender = msg->Sender;
    *outReceiver = msg->Receiver;
    *outLastMsgID = lastMsgID;

    if (msg->Sender != 0)
    {
        CWatchable const* const watch = WatchableOf(CommObjectOf(msg->Sender));
        if (watch != m_Speaker.Target())
        {
            m_Speaker.Set(watch);
        }
        m_WatchSpeaker = true;
    }
    else
    {
        if (m_Speaker.Target() != nullptr)
        {
            m_Speaker.Set(nullptr);
        }
        m_WatchSpeaker = false;
    }

    m_Timer = 0.0f;
    m_Cursor = 0;
    PlayLine(&m_Lines[0]);

    if (duck)
    {
        PushCommDuck();
        m_Ducking = true;
    }

    if (!staticSound)
        return;

    IDString staticID;
    staticID.ID = CreateID("comm_static_1");
    Archetype::ISound* const staticArch = LookupClientSoundArch(&staticID);
    ISoundSource* handle = nullptr;
    bool const started = PlayClientSoundArch(staticArch, nullptr, &handle, false);
    m_Static = handle;
    if (started)
    {
        SetClientSoundSourceType(m_Static, SOUND_SOURCE_VOICE);
    }
}

// A line that does not start is replaced by a wait of LINE_RETRY_SECONDS.
// Retail: 0x004cbfc0
bool CommVoice::PlayLine(CommLine* line)
{
    SoundPlayKey playKey = {};
    playKey.AttenuationDB = m_Attenuation + m_DuckDB;
    if (PlayVoiceMsgArch(line->Msg, &playKey, &line->Source))
    {
        SetClientSoundSourceType(line->Source, SOUND_SOURCE_VOICE);
        line->Source->SetAttenuation(m_Attenuation + m_DuckDB);
        return true;
    }
    m_Timer = LINE_RETRY_SECONDS;
    return true;
}

// The position is relative to the listener. Sounds from the front and from behind have the same
// pan.
// Retail: 0x004cc060
float CommVoice::Pan(float x, float y, float z)
{
    float const planarLength = sqrtf(x * x + y * y);
    if (fabsf(z) * PAN_PITCH_LIMIT > planarLength || planarLength <= PAN_MIN_DISTANCE)
    {
        return 0.0f;
    }
    float const angle = atan2f(-x, fabsf(y)) * (GetClientDialoguePanRange() * PAN_RANGE_SCALE);
    float const factor = GetClientDialoguePanFactor();
    float const cosine = std::max<float>(cosf(angle), factor * PAN_FLOOR_SCALE);
    return factor * -sinf(angle) * PAN_SCALE / cosine;
}

CommWindow::CommWindow()
    : Open(false),
      OpenFraction(0.0f),
      FlyTime(0.5f),
      OpenRequest(false),
      CloseRequest(false),
      StaticFlag(true)
{
    Rect[0] = 0;
    Rect[1] = 0;
    Rect[2] = 1;
    Rect[3] = 1;
    WinPos = {0.3f, 0.3f, -1.0f};
    BtnPos = {0.0f, 0.0f, -2.0f};
    WinSizeX = 0.2f;
    WinSizeY = 0.2f;
    for (int index = 0; index < 4; ++index)
    {
        TransformSetIdentity(CornerXform[index]);
    }
}

// Retail: 0x004cab70
CommWindow::~CommWindow()
{
    if (Corner.HasInstance())
    {
        Corner.ReleaseWithAnim();
    }
}

// Retail: 0x004ccbd0
bool CommWindow::ReadINI(INIReader& reader)
{
    if (reader.IsValue("corner"))
    {
        Corner.LoadFromPath(reader.GetValueString(), 0, false);
        Corner.SetColor(g_NNPaletteCyan);
        return true;
    }
    if (reader.IsValue("btn_pos"))
    {
        BtnPos = reader.GetVector();
        return true;
    }
    if (reader.IsValue("win_pos"))
    {
        WinPos = reader.GetVector();
        return true;
    }
    if (reader.IsValue("win_size"))
    {
        WinSizeX = reader.GetValueFloat(0);
        WinSizeY = reader.GetValueFloat(1);
        return true;
    }
    if (reader.IsValue("fly_time"))
    {
        FlyTime = reader.GetValueFloat(0);
        return true;
    }
    if (reader.IsValue("static"))
    {
        StaticFlag = reader.GetValueFloat(0) != 0.0f;
        return true;
    }
    return false;
}

// Places the four corners, which open from the button to the window, and finds the screen
// rectangle for the noise.
// Retail: 0x004ccde0
void CommWindow::Layout(ICamera* cam)
{
    float const grow = std::clamp(OpenFraction * CORNER_OPEN_RATE, 0.0f, 1.0f);
    float const size = std::clamp(OpenFraction, 0.0f, 1.0f);

    Vector const centre = BtnPos + (WinPos - BtnPos) * grow;
    float const halfW = size * WinSizeX * HALF;
    float const halfH = size * WinSizeY * HALF;

    Win3DIdentityRotation3X3(&CornerXform[0].rotation);
    CornerXform[0].translation = centre + Vector{-halfW, halfH, 0.0f};

    CornerXform[1].rotation = EulerMatrix({0.0f, 180.0f, 0.0f});
    CornerXform[1].translation = centre + Vector{halfW, halfH, 0.0f};

    CornerXform[2].rotation = EulerMatrix({180.0f, 0.0f, 0.0f});
    CornerXform[2].translation = centre + Vector{-halfW, -halfH, 0.0f};

    CornerXform[3].rotation = EulerMatrix({180.0f, 180.0f, 0.0f});
    CornerXform[3].translation = centre + Vector{halfW, -halfH, 0.0f};

    Vector projected0;
    Vector projected3;
    cam->ProjectVec(&projected0, &CornerXform[0].translation);
    cam->ProjectVec(&projected3, &CornerXform[3].translation);
    Rect[0] = (int)projected0.x;
    Rect[1] = (int)projected0.y;
    Rect[2] = (int)projected3.x;
    Rect[3] = (int)projected3.y;
}

// Retail: 0x004cd160
void CommWindow::DrawCorners()
{
    CEngineLight::ClearRegisteredList();
    unsigned char const white[3] = {0xff, 0xff, 0xff};
    EngineLightSetAmbientRGBBytes(white);
    if (!Corner.HasInstance())
    {
        return;
    }
    Win3DApplyCamera(AsCamera(Win3DGetCamera()));
    for (int index = 0; index < 4; ++index)
    {
        Corner.SetMatrix(&CornerXform[index]);
        Corner.Render(Win3DGetCamera(), 0x100);
    }
}

// Retail: 0x004ca690
CommChannel::CommChannel()
    : m_Body(nullptr),
      m_NoPortrait(false),
      m_NameIDs(0),
      m_Linger(0.0f),
      m_CommText(nullptr),
      m_WasBusy(false),
      m_CompleteSender(0),
      m_CompleteReceiver(0),
      m_CompleteMsgID(0)
{
    memset(&m_SpeakerRotate, 0, sizeof(m_SpeakerRotate));
    memset(&m_MaleOffset, 0, sizeof(m_MaleOffset));
    memset(&m_FemaleOffset, 0, sizeof(m_FemaleOffset));
}

// Retail: 0x004ca940
CommChannel::~CommChannel()
{
    if (m_CommText != nullptr)
    {
        CWin3D::DeleteTree(m_CommText);
    }
    StopStatic();
    StopLines();
    DropDucking();
}

// The window stays as it is.
// Retail: 0x004cabd0
void CommChannel::Reset()
{
    if (m_CommText != nullptr)
    {
        CWin3D::DeleteTree(m_CommText);
        m_CommText = nullptr;
    }
    StopStatic();
    StopLines();
    DropDucking();
    ResetState();
    m_Body = nullptr;
    m_NoPortrait = false;
    m_WasBusy = false;
    m_CompleteSender = 0;
    m_CompleteReceiver = 0;
    m_CompleteMsgID = 0;
}

// Retail: 0x004cad10
void CommChannel::PlayNoPortrait(CommMessage const* msg, bool positionalArg)
{
    Reset();
    Play(msg, false, false, positionalArg, &m_CompleteSender, &m_CompleteReceiver, &m_CompleteMsgID);
    m_Linger = msg->Linger;
}

// Opens the window with the head of the speaker and the caption.
// Retail: 0x004cb250
void CommChannel::Appearance(CObject* speakerObject, CObject*,
                              Costume speakerCostume, unsigned nameIDs,
                              CVoiceProfile* profile, CWin3D* parent)
{
    Reset();
    CWatchable const* const watch = WatchableOf(speakerObject);
    if (watch != GetSpeaker().Target())
    {
        GetSpeaker().Set(watch);
    }
    m_NameIDs = nameIDs;
    m_Window.OpenRequest = true;
    m_Window.CloseRequest = false;
    m_Window.Open = true;

    // Without the performance option there is no head.
    if (GetPerfOptionSlot(PERF_SLOT_DYNAMIC_COMM_HEAD) > 0.0f)
    {
        CreatePortrait(speakerCostume, profile);
    }
    else
    {
        m_Body = nullptr;
        m_NoPortrait = true;
    }

    if (m_CommText == nullptr)
    {
        m_CommText = static_cast<CNNTextControl*>(WinFactoryCreate("CommText", "TextControl", parent,
                                                                nullptr));
    }
    if (m_CommText == nullptr)
    {
        return;
    }
    m_CommText->ShowAndActivate();
    Vector const textPos = {-0.51f, 0.229f, -1.0f};
    m_CommText->Init("Normal", &textPos, nullptr, 0.129f, 0.06f, 1.0f, NO_TEXT, FONT_ALIGN_CENTER,
                     NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    FontString* const font = m_CommText->GetFontString();
    font->EnableMultiLine();
    m_CommText->SetColourOverride(g_HUDChromeColorRGBA, true);

    if (BuildCaption())
    {
        m_CommText->SetText(g_NNTextScratchB);
    }
}

// Poses the head as hud.ini says. The scripts of the voice run once to settle the pose and then
// start again for the window.
void CommChannel::CreatePortrait(Costume const& costume, CVoiceProfile* profile)
{
    m_Body = g_EngineCharacterCache.FindOrCreate(costume);
    if (m_Body == nullptr)
    {
        return;
    }
    int const gender = GetCostumeDescriptions()->GetCostumeGender(costume);
    Transform pose;
    pose.rotation = m_SpeakerRotate;
    if (gender == GENDER_MALE)
    {
        pose.translation = m_MaleOffset;
    }
    else if (gender == GENDER_FEMALE)
    {
        pose.translation = m_FemaleOffset;
    }
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "Invalid gender for comm appearance\n");
        pose.translation = m_MaleOffset;
    }
    if (m_Body->GetDeformable() != nullptr)
    {
        DALib::g_Deform->SetHeight(m_Body->GetDeformable(), pose.translation.y);
    }
    DALib::g_Deform->SetPosePos(m_Body->GetDeformable(), &pose.translation);
    DALib::g_Deform->SetPoseOri(m_Body->GetDeformable(), &pose.rotation);

    std::list<std::string> const& scripts = profile->GetScripts();
    for (std::string const& script : scripts)
    {
        char const* const scriptName = script.c_str();
        int const playbackSlot = AssignScriptSlot(m_Body, scriptName);
        if (playbackSlot == -1)
            continue;
        void* const animScript =
            GetCharacterInfoDB()->AcquireScriptByName(m_Body->GetAnimName(playbackSlot).Data);
        // The floats go through as their bits.
        if (DALib::g_Deform->Play(m_Body->GetDeformable(), &m_Body->GetMutableAnimID(playbackSlot), animScript,
                                const_cast<char*>(scriptName), nullptr, nullptr,
                                BitCast<void*>(1.0f), BitCast<void*>(1.0f), nullptr,
                                BitCast<void*>(-1.0f), nullptr) == 0)
            continue;

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: failed to play character animation '%s'\n",
              __FILE__, __LINE__, scriptName);
    }

    float remaining = APPEARANCE_WARM_UP;
    do
    {
        float const step = std::min<float>(remaining, ADVANCE_STEP);
        m_Body->Advance(step);
        remaining -= step;
    } while (remaining > 0.0f);

    m_Body->StopAnimations();

    for (std::string const& script : scripts)
    {
        char const* const scriptName = script.c_str();
        int const playbackSlot = AssignScriptSlot(m_Body, scriptName);
        if (playbackSlot == -1)
            continue;
        void* const animScript =
            GetCharacterInfoDB()->AcquireScriptByName(m_Body->GetAnimName(playbackSlot).Data);
        if (DALib::g_Deform->Play(m_Body->GetDeformable(), &m_Body->GetMutableAnimID(playbackSlot), animScript,
                                const_cast<char*>(scriptName), nullptr,
                                BitCast<void*>(0.3f), BitCast<void*>(1.0f),
                                BitCast<void*>(1.0f),
                                reinterpret_cast<void*>(2),
                                BitCast<void*>(-1.0f), nullptr) != 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: failed to play character animation '%s'\n",
                  __FILE__, __LINE__, scriptName);
        }
    }
}

// The caption in g_NNTextScratchB: pilot and group, or the name of the object, then m_NameIDs
// when there is only one line. False without a text.
bool CommChannel::BuildCaption()
{
    g_NNTextScratchB[0] = 0;
    int lineCount = 0;
    CSimple* const watched = SimpleOfWatchable(GetSpeaker().Target());
    if (watched != nullptr)
    {
        HUDWideText pilot = {nullptr, 0};
        if (GetShipPilotNameWhole(ObjectOfSimple(watched), &pilot) != 0)
        {
            wcscat(g_NNTextScratchB, pilot.Text);
            lineCount = 1;
        }
        CSimple* const again = SimpleOfWatchable(GetSpeaker().Target());
        if (again != nullptr &&
            IsObjectClass(again, CObject::CLASS_SHIP))
        {
            unsigned const groupIDs = static_cast<CShip const*>(ObjectOfSimple(again))->GetGroupName();
            if (groupIDs != 0)
            {
                AppendCaptionLine(groupIDs, lineCount);
            }
        }
        if (lineCount == 0)
        {
            unsigned const nameIDsOfObject =
                GetObjectIDsName(ObjectOfSimple(SimpleOfWatchable(GetSpeaker().Target())));
            if (nameIDsOfObject != 0)
            {
                AppendCaptionLine(nameIDsOfObject, lineCount);
            }
        }
        if (pilot.Text != nullptr)
        {
            free(pilot.Text);
        }
    }
    if (m_NameIDs != 0 && lineCount < 2)
    {
        AppendCaptionLine(m_NameIDs, lineCount);
    }
    return lineCount > 0;
}

// True while the channel is idle. It stays busy for the linger time after the last line. The end
// is reported once.
// Retail: 0x004cbc40
bool CommChannel::TickVoice(float dt)
{
    bool const noLines = m_Lines.empty();
    if ((IsSpeakerWatched() && SimpleOfWatchable(GetSpeaker().Target()) == nullptr) || noLines)
    {
        StopVoice();
    }
    else
    {
        CommLine* const current = &m_Lines[m_Cursor];
        float panValue = 0.0f;
        if (!CSpaceApp::GetScriptCameraLatch() && IsPositional())
        {
            ICamera* const listener = GetClientSoundListenerObject();
            CSimple const* const speakerSimple = SimpleOfWatchable(GetSpeaker().Target());
            if (speakerSimple != nullptr && listener != nullptr)
            {
                Vector const local =
                    InverseTransformPoint(listener->GetTransform(), speakerSimple->GetPosition());
                panValue = Pan(local.x, local.y, local.z);
            }
        }
        if (current->Source != nullptr)
        {
            current->Source->SetPan(panValue);
            current->Source->SetAttenuation(GetDuckDB() + GetAttenuation());
        }
        if (current->Source != nullptr && current->Source->IsFinished() != 0)
        {
            ++m_Cursor;
            if (m_Cursor == m_Lines.size())
            {
                StopVoice();
            }
            else
            {
                PlayLine(&m_Lines[m_Cursor]);
            }
        }
        else if (m_Timer > 0.0f)
        {
            m_Timer -= dt;
            if (m_Timer < 0.0f)
            {
                StopVoice();
            }
        }
    }

    bool busy = m_Window.Open && !m_Window.CloseRequest;
    if (!IsSpeakerWatched() || SimpleOfWatchable(GetSpeaker().Target()) != nullptr)
    {
        busy = true;
    }
    else if (!busy)
    {
        if (m_Linger > 0.0f)
        {
            m_Linger -= dt;
        }
        busy = m_Linger > 0.0f;
    }
    bool const finished = !busy;
    if (m_WasBusy)
    {
        if (!busy)
        {
            m_WasBusy = false;
            if (SinglePlayer() || s_ReportCompleteInMultiplayer)
            {
                g_Server->CommComplete(m_CompleteSender, m_CompleteReceiver, m_CompleteMsgID,
                                       CommResult::SUCCESS);
            }
        }
    }
    else if (busy)
    {
        m_WasBusy = true;
    }
    return finished;
}

void CommChannel::CloseWindow()
{
    m_Window.OpenRequest = false;
    m_Window.CloseRequest = true;
    m_Body = nullptr;
    if (m_CommText != nullptr)
    {
        m_CommText->HideAndDeactivate();
    }
}

// Opens or closes the window and moves the camera of the head to it.
// Retail: 0x004cc140
void CommChannel::WindowTick(float dt, CGameCamera* cam)
{
    if (!m_Window.Open)
    {
        return;
    }
    if (m_Window.OpenRequest)
    {
        m_Window.OpenFraction = 1.0f;
        m_Window.OpenRequest = false;
        m_Window.Open = true;
    }
    else if (m_Window.CloseRequest)
    {
        m_Window.OpenFraction = 0.0f;
        m_Window.CloseRequest = false;
        m_Window.Open = false;
    }
    m_Window.Layout(AsCamera(Win3DGetCamera()));

    Vector const upper = m_Window.CornerXform[0].translation;
    Vector const lower = m_Window.CornerXform[3].translation;
    int projected[4];
    int const* const screen = HUDProjectScreenRect(projected, &upper, &lower);
    int viewRect[4] = {screen[0], screen[1], screen[2], screen[3]};
    cam->SetViewportEx(viewRect, 1);

    if (!m_Window.Open)
    {
        return;
    }
    if (m_Body != nullptr && dt > 0.0f)
    {
        float remaining = dt;
        do
        {
            float const step = std::min<float>(remaining, ADVANCE_STEP);
            m_Body->Advance(step);
            remaining -= step;
        } while (remaining > 0.0f);
    }
    if (IsSpeakerWatched() && SimpleOfWatchable(GetSpeaker().Target()) == nullptr && m_Window.Open &&
        !m_Window.CloseRequest)
    {
        CloseWindow();
    }
}

// Retail: 0x004cc2c0
void CommChannel::Cancel()
{
    if (m_Window.Open && !m_Window.CloseRequest)
    {
        CloseWindow();
    }
    if (SinglePlayer() || s_ReportCompleteInMultiplayer)
    {
        g_Server->CommComplete(m_CompleteSender, m_CompleteReceiver, m_CompleteMsgID,
                               CommResult::CANCELLED);
    }
    StopVoice();
}

// Retail: 0x004cc440
void CommChannel::DrawFrame()
{
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_FOG);
    ICamera* const cam = AsCamera(Win3DGetCamera());
    Win3DSetViewport(cam, __FILE__, __LINE__);
    Win3DApplyCamera(cam);
    CEngineLight::ClearRegisteredList();
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, -1);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);

    float const winX = m_Window.WinPos.x;
    float const winY = m_Window.WinPos.y;
    float const winZ = m_Window.WinPos.z;
    Transform model;
    TransformSetIdentity(model);
    Win3DBindModelview(nullptr, &model);

    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, D3DBLEND_ZERO);
    Win3DBegin(WIN3D_LINES);
    Win3DColor4Ubv(g_HUDChromeColorRGBA);

    float const left = winX - FRAME_INSET;
    float const top = winY + FRAME_INSET;
    float const right = left + FRAME_SIZE;
    float const bottom = top - FRAME_SIZE;
    Win3DVertex3f(left, top, winZ);
    Win3DVertex3f(right, top, winZ);
    Win3DVertex3f(right, top, winZ);
    Win3DVertex3f(right, bottom, winZ);
    Win3DVertex3f(right, bottom, winZ);
    Win3DVertex3f(left, bottom, winZ);
    Win3DVertex3f(left, bottom, winZ);
    Win3DVertex3f(left, top, winZ);
    Win3DEnd();
}

// Retail: 0x004cc660
void CommChannel::DrawPortrait(CGameCamera* cam, CEngineLight* light, RpTextureHandle* backdropTexture)
{
    ICamera* const camIface = AsCamera(cam);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_BLEND);
    Win3DApplyCamera(camIface);
    Win3DSetViewport(camIface, __FILE__, __LINE__);
    Win3DDisable(WIN3D_BLEND);
    Win3DBindTexture(backdropTexture);
    Win3DColor3Ub(0x80, 0x80, 0xc8);
    Win3DBegin(WIN3D_QUADS);
    Win3DTexCoord2f(0.0f, 0.0f);
    Win3DVertex3f(-PORTRAIT_HALF, PORTRAIT_HALF, PORTRAIT_Z);
    Win3DTexCoord2f(PORTRAIT_U1, 0.0f);
    Win3DVertex3f(PORTRAIT_HALF, PORTRAIT_HALF, PORTRAIT_Z);
    Win3DTexCoord2f(PORTRAIT_U1, PORTRAIT_V1);
    Win3DVertex3f(PORTRAIT_HALF, -PORTRAIT_HALF, PORTRAIT_Z);
    Win3DTexCoord2f(0.0f, PORTRAIT_V1);
    Win3DVertex3f(-PORTRAIT_HALF, -PORTRAIT_HALF, PORTRAIT_Z);
    Win3DEnd();

    unsigned char const dim[3] = {0x14, 0x14, 0x14};
    EngineLightSetAmbientRGBBytes(dim);
    CEngineLight* const lights[1] = {light};
    EngineLightApplyList(lights, 1, camIface, nullptr);
    if (GetGameOption(GAME_OPT_LIGHTING) == 0)
    {
        unsigned char const full[3] = {0xff, 0xff, 0xff};
        EngineLightSetAmbientRGBBytes(full);
    }
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthFunc(D3DCMP_LESSEQUAL);
    Win3DSetDepthWrite(true);

    if (m_Body != nullptr && m_Body->GetDeformable() != nullptr)
    {
        int zeros[5] = {0, 0, 0, 0, 0};
        int outLOD = 0;
        DALib::g_Deform->SetLOD(m_Body->GetDeformable(), 0.0f, zeros);
        DALib::g_Deform->Draw(m_Body->GetDeformable(), cam, zeros, nullptr, &outLOD, 0);
        DALib::g_MaterialBatcher->FlushAll(true);
    }
    CEngineLight::ClearRegisteredList();
}

// Both texture offsets come from the same random number.
// Retail: 0x004cc9a0
void CommDrawStatic(int const* rect)
{
    TextureRef* const staticTexture = GetHUDStaticTexture();
    if (staticTexture->Texture == nullptr)
    {
        staticTexture->Load("static");
    }
    Win3DSetOrtho2D();
    Win3DBindTexture(staticTexture->GetGPUHandle(0));
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DColor3Ub(STATIC_BRIGHTNESS, STATIC_BRIGHTNESS, STATIC_BRIGHTNESS);
    switch (GetHUDStaticBlend())
    {
    case HUD_STATIC_BLEND_SRCALPHA_INVSRCALPHA:
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
        break;
    case HUD_STATIC_BLEND_SRCALPHA_ONE:
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_ONE);
        break;
    case HUD_STATIC_BLEND_SRCCOLOR_INVSRCALPHA:
        Win3DSetBlendFunc(D3DBLEND_SRCCOLOR, WIN3D_BLEND_INV_SRC_ALPHA);
        break;
    case HUD_STATIC_BLEND_SRCCOLOR_ONE:
        Win3DSetBlendFunc(D3DBLEND_SRCCOLOR, WIN3D_BLEND_ONE);
        break;
    case HUD_STATIC_BLEND_ONE_INVSRCALPHA:
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_INV_SRC_ALPHA);
        break;
    case HUD_STATIC_BLEND_ONE_ONE:
        Win3DColor3Ub(0x80, 0x80, 0x80);
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);
        break;
    case HUD_STATIC_BLEND_OPAQUE:
        Win3DDisable(WIN3D_BLEND);
        Win3DSetBlendFunc(D3DBLEND_SRCCOLOR, D3DBLEND_INVSRCCOLOR);
        break;
    default:
        return;
    }
    int const random = rand();
    float const u = (random & STATIC_U_MASK) * s_StaticUvStep;
    float const v = ((random >> STATIC_V_SHIFT) & STATIC_V_MASK) * s_StaticUvStep;
    Win3DBegin(WIN3D_QUADS);
    Win3DTexCoord2f(u, v);
    Win3DVertex3f((float)rect[0], (float)rect[1], 0.0f);
    float const u1 = u + 1.0f;
    Win3DTexCoord2f(u1, v);
    Win3DVertex3f((float)rect[2], (float)rect[1], 0.0f);
    float const v1 = v + 1.0f;
    Win3DTexCoord2f(u1, v1);
    Win3DVertex3f((float)rect[2], (float)rect[3], 0.0f);
    Win3DTexCoord2f(u, v1);
    Win3DVertex3f((float)rect[0], (float)rect[3], 0.0f);
    Win3DEnd();
}

// Retail: 0x004cd350
CHUD_Receiver::CHUD_Receiver(INIReader& reader) : m_Light(nullptr), m_LowEndCommButton(nullptr)
{
    m_PlayerSlot.Inbox = nullptr;
    m_PlayerSlot.Channel = nullptr;
    m_PlayerSlot.Priority = 0;
    m_PlayerSlot.Active = false;
    m_PlayerSlot.Deferred = false;
    m_OtherSlot = m_PlayerSlot;
    memset(&m_SpeakerRotate, 0, sizeof(m_SpeakerRotate));
    memset(&m_MaleOffset, 0, sizeof(m_MaleOffset));
    memset(&m_FemaleOffset, 0, sizeof(m_FemaleOffset));

    CWin3D::Reparent(this, nullptr);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_Camera.ZNear = 1.4f;
    m_Camera.ZFar = 50.0f;

    while (reader.ReadValue())
    {
        if (m_PlayerChannel.m_Window.ReadINI(reader))
        {
            continue;
        }
        if (reader.IsValue("speaker_offset"))
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: speaker_offset is obsolete in hud ini file %s, use "
                  "male_speaker_offset or female_speaker_offset instead\n",
                  __FILE__, __LINE__, reader.GetFileName());
        }
        else if (reader.IsValue("male_speaker_offset"))
        {
            m_MaleOffset = reader.GetVector();
        }
        else if (reader.IsValue("female_speaker_offset"))
        {
            m_FemaleOffset = reader.GetVector();
        }
        else if (reader.IsValue("speaker_rotate"))
        {
            Vector const angles = reader.GetVector();
            Matrix const rotation = EulerMatrix(angles);
            m_SpeakerRotate = rotation;
        }
        else if (reader.IsValue("video_fovx"))
        {
            m_Camera.SetHalfFovX(reader.GetValueFloat(0));
        }
        else if (reader.IsValue("backdrop"))
        {
            m_Backdrop.Load(reader.GetValueString());
        }
    }

    m_Light = CreatePortraitLight();

    m_PlayerChannel.m_SpeakerRotate = m_SpeakerRotate;
    m_PlayerChannel.m_MaleOffset = m_MaleOffset;
    m_PlayerChannel.m_FemaleOffset = m_FemaleOffset;
    m_PlayerChannel.m_Window.WinPos = {-1.068f, 0.65f, -2.392f};

    m_PlayerSlot.Channel = &m_PlayerChannel;
    m_PlayerSlot.Inbox = &g_CommInboxPlayer;
    m_OtherSlot.Inbox = &g_CommInboxOther;
    m_OtherSlot.Channel = &m_OtherChannel;
    g_CommDuck.TargetDB = 0.0f;
    g_CommDuck.CurrentDB = 0.0f;
    g_CommDuck.FadeRemaining = -1.0f;
    g_CommDuck.RefCount = 0;
    SetHUDCommInstance(this);

    m_LowEndCommButton = WinFactoryCreate("LowEndCommButton", "ButtonControl", this, nullptr);
    if (m_LowEndCommButton == nullptr)
        return;

    Vector const commButtonOffset = {-0.1617f, 0.0986f, -0.362f};
    Vector const commButtonHalfExtents = {0.0f, 0.0f, 0.0f};
    static_cast<CNNButtonControl*>(m_LowEndCommButton)
        ->Init("interface\\HUD\\HUD_genericcomm.3db", nullptr, nullptr, nullptr,
               &commButtonOffset, nullptr, &commButtonHalfExtents, false, false, false, false,
               0, 0, 0);
    m_LowEndCommButton->HideAndDeactivate();
}

// The cache of heads goes with the comm window.
// Retail: 0x004ce8f0
CHUD_Receiver::~CHUD_Receiver()
{
    CWin3D::DeleteTree(m_LowEndCommButton);
    if (m_Backdrop.Texture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(m_Backdrop.Texture);
        m_Backdrop.Texture = nullptr;
    }
    if (m_Light != nullptr)
    {
        delete m_Light;
    }
    g_EngineCharacterCache.DeleteAll();
    SetHUDCommInstance(nullptr);
    m_Camera.ClearWatched();
}

// Retail: 0x004cdf30
bool CHUD_Receiver::Init()
{
    g_CommInboxPlayer.Count = 0;
    g_CommInboxOther.Count = 0;
    return true;
}

// Retail: 0x00406d10
void CHUD_Receiver::UpdateInactive()
{
    Update();
}

// The new ducking applies to the second channel.
// Retail: 0x004cd9d0
void CHUD_Receiver::Update()
{
    if (m_PlayerChannel.m_Window.Open &&
        (!(GetPerfOptionSlot(PERF_SLOT_DYNAMIC_COMM_HEAD) > 0.0f) || m_PlayerChannel.m_NoPortrait))
    {
        m_LowEndCommButton->ShowAndActivate();
    }
    else
    {
        m_LowEndCommButton->HideAndDeactivate();
    }
    if (ShouldSkipLocalServerTick())
    {
        return;
    }
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        if (child->HasFlag(WIN3D_ACTIVE))
        {
            child->Update();
        }
        else
        {
            child->UpdateInactive();
        }
        child = next;
    }

    float const dt = (float)GetClientFrameTimeCapped();
    UpdateSlot(&m_PlayerSlot, dt);
    UpdateSlot(&m_OtherSlot, dt);
    ClientSoundFadeDB(g_CommDuck.CurrentDB, g_CommDuck.TargetDB, dt, &g_CommDuck.FadeRemaining,
                      &g_CommDuck.CurrentDB);
    if (m_OtherSlot.Channel != nullptr)
    {
        m_OtherSlot.Channel->m_DuckDB = g_CommDuck.CurrentDB;
    }
    m_PlayerChannel.WindowTick(dt, &m_Camera);
}

// The camera of the HUD is set again after the head.
// Retail: 0x004cd8a0
void CHUD_Receiver::Draw()
{
    if (IsLetterboxVisible() || GetGameOption(GAME_OPT_HUD) == 0)
    {
        return;
    }
    if (IsNNNavMapOpen() && !s_ShowWindowOnNavMap)
    {
        return;
    }
    if (Win3DFindByName("NN_Trade") != nullptr)
    {
        return;
    }
    RpTextureHandle* const backdropTexture = m_Backdrop.GetGPUHandle(0);
    CEngineLight* const portraitLight = m_Light;
    if (m_PlayerChannel.m_Window.Open)
    {
        m_PlayerChannel.DrawFrame();
        if (GetPerfOptionSlot(PERF_SLOT_DYNAMIC_COMM_HEAD) > 0.0f)
        {
            ICamera* const win3DCam = AsCamera(Win3DGetCamera());
            if (m_PlayerChannel.m_Body != nullptr && m_PlayerChannel.m_Body->GetDeformable() != nullptr)
            {
                m_PlayerChannel.DrawPortrait(&m_Camera, portraitLight, backdropTexture);
                Win3DSetViewport(win3DCam, __FILE__, __LINE__);
            }
            Win3DSetViewport(win3DCam, __FILE__, __LINE__);
            m_PlayerChannel.m_Window.DrawCorners();
            Win3DSetOrtho2D();
            Win3DDisable(WIN3D_CULL_FACE);
            if (m_PlayerChannel.m_Window.StaticFlag)
            {
                CommDrawStatic(m_PlayerChannel.m_Window.Rect);
            }
        }
        ICamera* const win3DCam = AsCamera(Win3DGetCamera());
        Win3DSetViewport(win3DCam, __FILE__, __LINE__);
        Win3DApplyCamera(win3DCam);
    }
    DrawChildren();
}

// Retail: 0x004cdf40
int CHUD_Receiver::MaxVoicePriority(CommMessage const* msg)
{
    int best = NO_VOICE_PRIORITY;
    CVoiceProfile* const profile = LookupClientVoice(msg->VoiceID);
    if (profile == nullptr)
    {
        return NO_VOICE_PRIORITY;
    }
    for (int index = 0; index < msg->TextCount; ++index)
    {
        CVoiceMsg* const voiceMsg = profile->FindMessage(msg->TextIDs[index]);
        if (voiceMsg == nullptr)
            continue;

        int const priority = voiceMsg->GetPriority();
        if (priority > best)
        {
            best = priority;
        }
    }
    return best;
}

// Retail: 0x004cdfc0
void CHUD_Receiver::CommCancelled(CommMessage const* msg)
{
    if (SinglePlayer() || s_ReportCompleteInMultiplayer)
    {
        g_Server->CommComplete(msg->Sender, msg->Receiver, LastTextID(msg), msg->Result);
    }
}

// Looks at the first message of the queue. A message with a priority above
// g_CommConflictPriorityCutoff waits until the channel is free, any other is dropped while the
// channel is busy.
// Retail: 0x004ce4c0
void CHUD_Receiver::UpdateSlot(CommSlot* slot, float dt)
{
    bool const finished = slot->Channel->TickVoice(dt);
    if (finished)
    {
        slot->Priority = 0;
        slot->Active = false;
    }
    CommMessage head;
    if (!slot->Inbox->Peek(&head))
    {
        return;
    }
    int const best = MaxVoicePriority(&head);

    // A message with a negative priority is dropped while a higher one plays.
    bool droppedFlag = false;
    if (best < 0 && slot->Active && best < slot->Priority)
    {
        CommMessage dropped;
        slot->Inbox->Pop(&dropped);
        droppedFlag = true;
        dropped.Result = CommResult::CANCELLED;
        CommCancelled(&dropped);
    }
    // A higher message ends one with a negative priority.
    if (slot->Active && slot->Priority < 0 && best > slot->Priority)
    {
        slot->Channel->Cancel();
    }
    if (droppedFlag)
    {
        return;
    }
    if (finished)
    {
        slot->Inbox->Pop(&head);
        Dispatch(slot, &head);
        slot->Deferred = false;
    }
    else if (best > g_CommConflictPriorityCutoff)
    {
        if (!slot->Deferred)
        {
            slot->Deferred = true;
        }
    }
    else
    {
        CommMessage dropped;
        slot->Inbox->Pop(&dropped);
        dropped.Result = CommResult::CANCELLED;
        CommCancelled(&dropped);
    }
}

// The talking head only for a message to the player with a costume, and not under the letterbox.
// Messages between others have no window.
// Retail: 0x004ce000
void CHUD_Receiver::Dispatch(CommSlot* slot, CommMessage* msg)
{
    CVoiceProfile* const profile = LookupClientVoice(msg->VoiceID);
    if (profile == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid VOICE id (%u) attempted to speak\n",
              __FILE__, __LINE__, msg->VoiceID);
        return;
    }
    msg->Attenuation = 0.0f;

    CWatchable const* const targetWatch = CHUDItem::m_Target.Target();
    IObjRW* const targetRw = ObjRwFromWatchable(targetWatch);
    if (targetWatch != nullptr && targetRw != nullptr && msg->Sender != 0)
    {
        CObject* const senderObject = CommObjectOf(msg->Sender);
        if (senderObject == nullptr)
        {
            CommCancelled(msg);
            return;
        }
        if (!IsPlayerObjRwID(msg->Sender) && !SetDistanceAttenuation(msg, senderObject, targetRw))
        {
            CommCancelled(msg);
            return;
        }
    }

    slot->Priority = MaxVoicePriority(msg);
    slot->Active = true;

    if (!IsPlayerObjRwID(msg->Receiver) && !IsPlayerObjRwID(msg->Sender))
    {
        slot->Channel->PlayNoPortrait(msg, true);
        return;
    }

    bool const toPlayer = IsPlayerObjRwID(msg->Receiver);
    bool const fromPlayer = IsPlayerObjRwID(msg->Sender);
    bool const noCostume = msg->SenderCostume.PartIDs[COSTUME_HEAD] == 0 &&
                            msg->SenderCostume.PartIDs[COSTUME_BODY] == 0 &&
                            msg->SenderCostume.PartIDs[COSTUME_LEFT_HAND] == 0 &&
                            msg->SenderCostume.PartIDs[COSTUME_RIGHT_HAND] == 0 &&
                            msg->SenderCostume.AccessoryCount == 0;
    bool const letterbox = IsLetterboxVisible();
    if (toPlayer && !fromPlayer && !noCostume && !letterbox)
    {
        CommChannel* const channel = slot->Channel;
        channel->Reset();
        PlayOrRewindUISoundSlot(UI_SOUND_HUD_COMM_WINDOW);
        CObject* const senderObject = CommObjectOf(msg->Sender);
        CObject* const receiverObject = CommObjectOf(msg->Receiver);
        channel->Appearance(senderObject, receiverObject, msg->SenderCostume, msg->CaptionIDs,
                            profile, this);
        channel->Play(msg, false, true, false, &channel->m_CompleteSender, &channel->m_CompleteReceiver,
                      &channel->m_CompleteMsgID);
        channel->m_Linger = msg->Linger;
        return;
    }
    slot->Channel->PlayNoPortrait(msg, !letterbox);
}

// By the distance from the hull of the sender. False when a message between others is out of
// range.
bool CHUD_Receiver::SetDistanceAttenuation(CommMessage* msg, CObject* sender, IObjRW* listener)
{
    float const distance =
        (float)(LengthX87(sender->GetPosition() - listener->GetPosition()) - sender->GetRadius());
    if (IsPlayerObjRwID(msg->Receiver))
    {
        msg->Attenuation = !(g_CommPlayerFarDist > distance) ? g_CommPlayerFarDistAtten : 0.0f;
        return true;
    }

    float maxAtten = 0.0f;
    float startAtten = 0.0f;
    float maxDist = 0.0f;
    if (MaxVoicePriority(msg) > g_WallaPriorityCutoff)
    {
        maxDist = g_ChatterMaxDist;
        startAtten = g_ChatterStartAtten;
        maxAtten = g_ChatterMaxDistAtten;
    }
    else
    {
        maxDist = g_WallaMaxDist;
        startAtten = g_WallaStartAtten;
        maxAtten = g_WallaMaxDistAtten;
    }
    if (distance <= 0.0f)
    {
        msg->Attenuation = startAtten;
        return true;
    }
    if (distance > maxDist)
    {
        return false;
    }
    msg->Attenuation = startAtten + (maxAtten - startAtten) * (distance / maxDist);
    return true;
}

void SetHUDCommInstance(CHUD_Receiver* instance)
{
    s_HUDCommInstance = instance;
}

// Retail: 0x004cc880
bool HUDCommIsWatchedObjectID(unsigned objectID)
{
    CHUD_Receiver const* const instance = s_HUDCommInstance;
    if (instance == nullptr)
    {
        return false;
    }

    CSimple const* const first = SimpleOfWatchable(instance->GetOtherChannel().GetSpeaker().Target());
    if (first != nullptr && first->GetID() == objectID)
    {
        return true;
    }

    CSimple const* const second = SimpleOfWatchable(instance->GetPlayerChannel().GetSpeaker().Target());
    if (second != nullptr && second->GetID() == objectID)
    {
        return true;
    }
    return false;
}

// Retail: 0x004cc8d0
bool HUDCommIsWindowOpen()
{
    CHUD_Receiver const* const instance = s_HUDCommInstance;
    if (instance == nullptr)
    {
        return false;
    }
    bool const open = instance->GetPlayerChannel().GetWindow().Open;
    return !IsLetterboxVisible() && open;
}

// Retail: 0x004cc900
void HUDCommPreloadCostume(Costume const* speakerCostume)
{
    if (s_HUDCommInstance == nullptr)
    {
        return;
    }
    if (g_EngineCharacterCache.FindOrCreate(*speakerCostume) == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to load costume %d/%d\n", __FILE__, __LINE__,
              speakerCostume->PartIDs[COSTUME_BODY], speakerCostume->PartIDs[COSTUME_HEAD]);
    }
}

// Retail: 0x004a2c50
bool IsNNNavMapOpen()
{
    return Win3DFindByName("NeuroNetNavMap") != nullptr;
}
