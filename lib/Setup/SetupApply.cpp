#include "SetupApply.h"

SetupReply applySetup(SetupSession &s, ConfigRuntime &rt, const SetupRequest &r, uint32_t now)
{
    SetupReply rep;
    if (setupSubstate() != SetupSubstate::Idle && r.kind != SetupRequest::Kind::DiscoveryClose)
    {
        rep.refusal = SetupRefusal::Busy;
        return rep;
    }
    switch (r.kind)
    {
    case SetupRequest::Kind::DiscoveryStart:
        rep.refusal = setupStartDiscovery(now);
        return rep;
    case SetupRequest::Kind::DiscoveryClose:
        setupCloseDiscovery();
        return rep;
    case SetupRequest::Kind::Pair:
        if (!setupTryEnter(SetupSubstate::Pairing))
        {
            rep.refusal = SetupRefusal::Busy;
            return rep;
        }
        rep.refusal = setupPairCamera(r.bond, now);
        if (rep.refusal != SetupRefusal::None)
        {
            setupLeave(SetupSubstate::Pairing);
        }
        return rep;
    case SetupRequest::Kind::RemoveCamera: {
        const CommitResult c = setupRemoveCamera(r.slot);
        rep.status = c.status;
        rep.verdict = c.verdict;
        return rep;
    }
    case SetupRequest::Kind::SaveCameras:
        rep = applySetupRequest(rt, r);
        if (rep.ok())
        {
            setupCamerasSaved();
        }
        return rep;
    case SetupRequest::Kind::IdentifyStart:
        s.identifyAction = r.action;
        s.identify.start(now);
        return rep;
    case SetupRequest::Kind::IdentifyCancel:
        s.identify.abandon();
        return rep;
    case SetupRequest::Kind::None:
        break;
    case SetupRequest::Kind::SaveControls:
        break;
    case SetupRequest::Kind::SaveConfig:
        break;
    case SetupRequest::Kind::FactoryReset:
        if (!setupTryEnter(SetupSubstate::FactoryReset))
        {
            rep.refusal = SetupRefusal::Busy;
            return rep;
        }
        s.identify.abandon();
        if (!setupFactoryErase())
        {
            setupLeave(SetupSubstate::FactoryReset);
            rep.status = CommitStatus::StorageError;
        }
        return rep;
    }
    return applySetupRequest(rt, r);
}
