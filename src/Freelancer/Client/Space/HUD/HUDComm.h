// The comm window (CHUD_Receiver): talking head, caption and voice lines, and the queues that
// IClient::SendComm fills.
//
// Retail: freelancer.exe, Client\Space\HUD_Comm.cpp and Client\space\radio.h (the comm inbox).

#pragma once

// Channel A (m_PlayerChannel) has the window and plays messages that the player's ship sends or
// receives. Channel B (m_OtherChannel) only has a voice and plays all others.

#include "Common/Graphics/MeshHolder.h"
#include "Common/Costume.h"
#include "Common/Reputation.h"
#include "Server/IServerTypes.h"
#include "HUD.h"
#include "Space/Cameras/GameCam.h"
#include "Common/Graphics/ShapeDB.h"
#include "Interface/Win3D.h"
#include "X86Math/X86Math.h"

#include <memory>
#include <stddef.h>
#include <vector>

class INIReader;
class CNNTextControl;
struct CObject;
struct EngineCharacterBody;
struct CEngineLight;
struct CVoiceMsg;
struct CVoiceProfile;
struct ICamera;
struct ISoundSource;
struct RpTextureHandle;

struct CommMessage
{
    // TextCount is 1, all others are 0.
    CommMessage();

    WorldObjectID Sender;
    WorldObjectID Receiver;
    Costume SenderCostume;
    VoiceProfileID VoiceID;
    unsigned CaptionIDs;      // the last line of the caption, for example the name of the sender
    enum { TEXT_CAPACITY = 16 };
    VoiceLineID TextIDs[TEXT_CAPACITY];
    int TextCount;
    unsigned PermutationIDs;  // a string like "2, 0, 1" with the order of the lines; 0 = in order
    float Attenuation;        // dB, set from the distance when the message is played
    float Linger;             // seconds that the channel stays busy after the last line
    CommResult Result;        // sent to the server with a message that is dropped
};

unsigned const COMM_INBOX_CAPACITY = 16;

struct CommInbox
{
    CommInbox();

    // False when empty.
    bool Peek(CommMessage* out) const;
    // False when empty.
    bool Pop(CommMessage* out);

    unsigned Count;
    CommMessage Records[COMM_INBOX_CAPACITY];
};

// A message of the server. Dropped without a comm window. playerID and receiverIsOwnShip are not
// used.
void ClientSendComm(GameClientID playerID, WorldObjectID sender, WorldObjectID receiver,
                    VoiceProfileID voiceID, Costume const& senderCostume, unsigned captionIDs,
                    VoiceLineID const* textIDs, int textCount, unsigned permutationIDs, float linger,
                    bool receiverIsOwnShip);

struct CommDuck
{
    float TargetDB;
    float CurrentDB;      // The volume of channel B, dB.
    float FadeRemaining;  // Seconds. -1 = no fade.
    int RefCount;

    // The last release fades back to 0 dB in ducking_comm_up_time seconds (SoundCFG.ini).
    void Release();
};

struct CommLine
{
    CVoiceMsg* Msg;
    ISoundSource* Source;
};

class CommVoice
{
public:
    CommVoice();
    ~CommVoice();

    void ResetState();
    void StopLines();
    void StopVoice();
    void StopStatic();
    void DropDucking();

    // Starts a message. duck lowers the other sounds, positionalArg pans by the place of the
    // speaker. The out values are 0 when no line can be played.
    void Play(CommMessage const* msg, bool staticSound, bool duck, bool positionalArg,
              WorldObjectID* outSender, WorldObjectID* outReceiver, VoiceLineID* outLastMsgID);
    // Always true. A line that does not start is replaced by a wait.
    bool PlayLine(CommLine* line);
    // -100 to 100 from the place of the speaker relative to the listener. Uses
    // spaceflight_dialogue_pan_factor and spaceflight_dialogue_pan_range of SoundCFG.ini.
    static float Pan(float x, float y, float z);

    BaseWatcher const& GetSpeaker() const { return m_Speaker; }
    BaseWatcher& GetSpeaker() { return m_Speaker; }
    bool IsSpeakerWatched() const { return m_WatchSpeaker; }
    float GetAttenuation() const { return m_Attenuation; }
    float GetDuckDB() const { return m_DuckDB; }
    bool IsPositional() const { return m_Positional; }

private:
    friend class CHUD_Receiver;

    BaseWatcher m_Speaker;
    bool m_WatchSpeaker;           // The channel ends when the speaker no longer exists.
    ISoundSource* m_Static;

protected:
    float m_Timer;                  // Seconds until the channel gives up a line that did not start.

private:
    bool m_Ducking;
    float m_Attenuation;
    float m_DuckDB;                 // Channel B is lowered while a message with ducking plays.
    bool m_Positional;

protected:
    std::vector<CommLine> m_Lines;
    size_t m_Cursor;

private:
    CommVoice(CommVoice const&) = delete;
    CommVoice& operator=(CommVoice const&) = delete;
};

enum CommWindowState
{
    COMM_WINDOW_CLOSED,
    COMM_WINDOW_OPENING,  // laid out in the next frame
    COMM_WINDOW_OPEN,
    COMM_WINDOW_CLOSING,  // drawn until the next frame
};

class CommWindow
{
public:
    CommWindow();
    ~CommWindow();

    // Reads corner, btn_pos, win_pos, win_size and static. fly_time has no effect. False for
    // another key.
    bool ReadINI(INIReader& reader);
    void Layout(ICamera* cam);
    void DrawCorners();

    bool IsDrawn() const { return State != COMM_WINDOW_CLOSED; }
    // Not for a window that closes in the next frame.
    bool IsInUse() const { return State == COMM_WINDOW_OPENING || State == COMM_WINDOW_OPEN; }

    CommWindowState State = COMM_WINDOW_CLOSED;
    int Rect[4];                  // pixels, left, top, right, bottom
    Vector WinPos;
    Vector BtnPos;
    float WinSizeX;               // win_size
    float WinSizeY;
    bool StaticFlag;                 // static: noise over the window
    CClientMeshHolder Corner;
    Transform CornerXform[4];

private:
    CommWindow(CommWindow const&) = delete;
    CommWindow& operator=(CommWindow const&) = delete;
};

class CommChannel : public CommVoice
{
public:
    CommChannel();
    ~CommChannel();

    // Ends the message and removes the caption. The window stays as it is.
    void Reset();
    void PlayNoPortrait(CommMessage const* msg, bool positionalArg);
    // Opens the window with the head of the speaker, or only the caption when the performance
    // option for heads is off.
    void Appearance(CObject* speakerObject, Costume speakerCostume, unsigned nameIDs,
                    CVoiceProfile* profile, CWin3D* parent);
    // True while the channel is idle. At the end of a message the server gets CommComplete.
    bool TickVoice(float dt);
    // Also advances the head and closes the window when the speaker no longer exists.
    void WindowTick(float dt, CGameCamera* cam);
    // The server gets CommComplete with CANCELLED now and none at the end of the linger time.
    void Cancel();
    void CloseWindow();
    void DrawFrame();
    void DrawPortrait(CGameCamera* cam, CEngineLight* light, RpTextureHandle* backdropTexture);

    CommWindow const& GetWindow() const { return m_Window; }

private:
    friend class CHUD_Receiver;

    void CreatePortrait(Costume const& costume, CVoiceProfile* profile);
    bool BuildCaption(std::wstring& caption);

    CommWindow m_Window;
    EngineCharacterBody* m_Body;
    bool m_NoPortrait;
    Matrix m_SpeakerRotate;
    Vector m_MaleOffset;
    Vector m_FemaleOffset;
    unsigned m_NameIDs;
    float m_Linger;
    CNNTextControl* m_CommText;
    bool m_WasBusy;
    bool m_Cancelled;
    WorldObjectID m_CompleteSender;
    WorldObjectID m_CompleteReceiver;
    VoiceLineID m_CompleteMsgID;

    CommChannel(CommChannel const&) = delete;
    CommChannel& operator=(CommChannel const&) = delete;
};

struct CommSlot
{
    CommInbox Inbox;
    CommChannel* Channel = nullptr;
    int Priority = 0;             // of the message that plays
    bool Active = false;
    // The first message of the queue has ended the one before and plays when the channel is free.
    bool Interrupted = false;
    bool Deferred = false;
};

// The noise of [HUD] static_txm over rect, in pixels.
void CommDrawStatic(int const* rect);

class CHUD_Receiver : public CWin3D, public CHUDItem
{
public:
    explicit CHUD_Receiver(INIReader& reader);
    ~CHUD_Receiver() override;

    void Update() override;
    void UpdateInactive() override;
    void Draw() override;

    // The channel of the player gets the message when the player's ship sends or receives it. A
    // full queue drops it with a warning.
    void Queue(CommMessage const& msg);
    void Dispatch(CommSlot* slot, CommMessage* msg);
    void UpdateSlot(CommSlot* slot, float dt);
    // -100 when the voice has none of the lines.
    static int MaxVoicePriority(CommMessage const* msg);
    // Tells the server that a message was not played. Only in single player, or with
    // report_complete_in_multiplayer.
    static void CommCancelled(CommMessage const* msg);

    CommChannel const& GetPlayerChannel() const { return m_PlayerChannel; }
    CommChannel& GetPlayerChannel() { return m_PlayerChannel; }
    CommChannel const& GetOtherChannel() const { return m_OtherChannel; }
    CommChannel& GetOtherChannel() { return m_OtherChannel; }

private:
    // False when the sender is not in space or too far away. Sets the attenuation of the message.
    bool IsAudible(CommMessage* msg) const;
    static bool SetDistanceAttenuation(CommMessage* msg, CObject const* sender, IObjRW const* listener);

    CommChannel m_PlayerChannel;
    CommChannel m_OtherChannel;
    CommSlot m_PlayerSlot;
    CommSlot m_OtherSlot;
    TextureRef m_Backdrop;
    Matrix m_SpeakerRotate;
    Vector m_MaleOffset;
    Vector m_FemaleOffset;
    CGameCamera m_Camera;               // video_fovx
    std::unique_ptr<CEngineLight> m_Light;
    CWin3D* m_LowEndCommButton;

private:
    CHUD_Receiver(CHUD_Receiver const&) = delete;
    CHUD_Receiver& operator=(CHUD_Receiver const&) = delete;
};

void SetHUDCommInstance(CHUD_Receiver* instance);

// True when one of the channels plays a message of this object.
bool HUDCommIsWatchedObjectID(WorldObjectID objectID);
// False under the letterbox.
bool HUDCommIsWindowOpen();
// Builds the head before the first message needs it.
void HUDCommPreloadCostume(Costume const* speakerCostume);

bool IsNNNavMapOpen();
