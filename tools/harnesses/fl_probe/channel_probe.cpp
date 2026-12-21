// Exercise the client DLL through its public interface. No object addresses appear in the trace.
#include "EngBase/EngBase.h"

#include <cstdio>

namespace {
struct ProbeOwner : IChannelOwner {
    int calls = 0;
    float lastTime = 0;

    bool Apply(float* sampled, unsigned long, const ChannelBinding*, float time) override {
        ++calls;
        lastTime = time;
        *sampled = time;
        return false;
    }
};
}

void ProbeChannelPlayback(void (*emit)(const char*)) {
    HMODULE dalib = GetModuleHandleA("DALib.dll");
    if (!dalib) {
        emit("\"event\":\"channel_error\",\"reason\":\"dalib\"");
        return;
    }
    auto channels = reinterpret_cast<IChannel**>(GetProcAddress(dalib, "?g_Channel@DALib@@3PAUIChannel@@A"));
    auto animation = reinterpret_cast<IAnimation2**>(GetProcAddress(dalib, "?g_Anim@DALib@@3PAUIAnimation2@@A"));
    if (!channels || !*channels || !animation || !*animation) {
        emit("\"event\":\"channel_error\",\"reason\":\"interfaces\"");
        return;
    }

    // Only advance our own mixer. A root binding writes no pose to the scene.
    IChannel* api = *channels;
    ProbeOwner owner;
    ChannelBinding binding = {BIND_KIND_ROOT, nullptr, &owner, INVALID_INSTANCE_INDEX};
    const long mixer = reinterpret_cast<long>(&owner);
    const unsigned long key = api->CreateTyped(&owner, TYPED_TYPE_SCALAR, &binding, mixer);
    if (!key || key == 0xFFFFFFFF) {
        emit("\"event\":\"channel_error\",\"reason\":\"create\"");
        return;
    }
    auto record = [&](const char* step, unsigned long result) {
        ChannelBinding bound = {};
        api->GetBinding(&bound, key);
        char line[480];
        std::snprintf(line, sizeof(line),
                      "\"event\":\"channel_sample\",\"type\":\"%s\",\"result\":%lu,\"time\":%.6f,"
                      "\"in_mixer\":%u,\"kind\":%lu,\"context\":%d,\"calls\":%d,\"last_time\":%.6f",
                      step, result, api->GetTime(key), (unsigned)api->InMixer(key), bound.Kind,
                      bound.SinkContext == &owner, owner.calls, owner.lastTime);
        emit(line);
    };
    ChannelPlayHeader header = {0, 0, 2.0f, 0, 1, 1, nullptr};
    record("play", api->Play(key, &header));
    (*animation)->MixerWalk(mixer, 0.125f);
    record("advance", owner.calls);
    record("seek", api->SetTime(key, 0.75f));
    record("resume", api->SetTime(key, -2.0f));
    record("reject", api->SetTime(key, -3.0f));
    record("stop", api->StopGraph(key));
    record("stop_again", api->StopGraph(key));
    header.StartTime = -2.0f;
    header.Rate = -1.0f;
    record("reverse", api->Play(key, &header));
    (*animation)->MixerWalk(mixer, 0.125f);
    record("reverse_tick", owner.calls);
    record("destroy", api->Destroy(key));
}
