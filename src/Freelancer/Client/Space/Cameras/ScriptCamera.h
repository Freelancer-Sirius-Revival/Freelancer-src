// The camera of a Thorn script: cutscenes, rides on a trade lane and jumps.
//
// Retail: freelancer.exe, Client\space\scriptcam.cpp (printed by the load-failure warning).

#pragma once

// The camera gives the script two IGeoTransformControl sinks. The script writes the position of the
// view to one and reads the position of the watched object from the other.

#include "GameCam.h"
#include "Thorn/Thorn.h"

#include "Thorn/Controls.h"

#include <stddef.h>

struct IScriptEngine;

struct CScriptCamSink : IGeoTransformControl
{
private:
    int            m_RefCount;

public:
    CScriptCamSink() : m_RefCount(1) {}

    Genresult DACOM_API QueryInterface(const char* iid, void** out);
    unsigned long DACOM_API AddRef();
    unsigned long DACOM_API Release();
};

// The view, written by the script in its own frame.
struct CScriptCamTransform : CScriptCamSink
{
private:
    Vector          m_Position = {};
    Matrix         m_Orientation = {};

public:
    Genresult DACOM_API SetPosition(const Vector* position3);
    Genresult DACOM_API SetOrientation(const Matrix* orientation9);
    Genresult DACOM_API GetPosition(Vector* outPosition3);
    Genresult DACOM_API GetOrientation(Matrix* outOrientation9);
};

// The watched object, which the script reads as main_object in its own frame. Setting a position or
// orientation does nothing.
struct CScriptCamObjectTransform : CScriptCamSink
{
private:
    BaseWatcher    m_Watched;
    Transform      m_ReferenceFrame;      // the frame of the script
    Matrix         m_ObjectOrientation;   // at the last read
    Vector         m_ObjectPosition;      // at the last read

public:
    CScriptCamObjectTransform();

    const BaseWatcher& GetWatched() const { return m_Watched; }
    BaseWatcher& GetWatched() { return m_Watched; }
    void SetReferenceOrientation(const Matrix& value) { m_ReferenceFrame.rotation = value; }
    void SetReferencePosition(const Vector& value) { m_ReferenceFrame.translation = value; }

    Genresult DACOM_API SetPosition(const Vector* position3);
    Genresult DACOM_API SetOrientation(const Matrix* orientation9);
    Genresult DACOM_API GetPosition(Vector* outPosition3);
    Genresult DACOM_API GetOrientation(Matrix* outOrientation9);
};

// A longer script name is cut.
enum { SCRIPT_CAMERA_NAME_MAX = 0x103, SCRIPT_CAMERA_NAME_BYTES = 0x104 };

struct CScriptCamera : CGameCamera
{
    // Deactivate must have released the script.
    ~CScriptCamera();
    const char* GetName() const override;
    bool IsFinished() const override;
    bool Activate(const int* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;

private:
    // Null without a script.
    IScriptEngine*             m_Script;

    CScriptCamTransform        m_CameraTransform;
    CScriptCamObjectTransform  m_ObjectTransform;

    int                        m_CameraEntity;    // -1 when unbound
    int                        m_ObjectEntity;    // -1 when unbound

    char                       m_Name[SCRIPT_CAMERA_NAME_BYTES];

    Transform                  m_StartTransform;

public:
    CScriptCamera();

    // Sets the script and the object; a running script is freed first. Without a name there is no
    // script, without a transform the last starting transform stays.
    void Setup(const char* scriptName, const IObjRW* object, const Transform* transform);

private:
    // Frees the script and forgets its name and the watched object.
    void TearDownScript();
};

const char* ScriptCameraName();
