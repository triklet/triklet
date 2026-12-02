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
    // The bind claims the session before it starts, so an upload arriving on
    // the server's task in the same instant finds it taken. A bind that did not
    // start gives it back at once.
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
    // An operation starts on an explicit user action and nothing else.
    // None of the three writes configuration; all answer Ok.
    case SetupRequest::Kind::IdentifyStart:
        // Deliberate control movements must not reach a
        // camera. The operation being active is the routing gate's own term
        // (setupControlsLive), so nothing here has to be turned off.
        s.identifyAction = r.action;
        s.identify.start(now);
        return rep;
    case SetupRequest::Kind::IdentifyCancel:
        s.identify.abandon();
        return rep;
    case SetupRequest::Kind::None:
        break;
    // Save Changes reconfigures and re-baselines the set; from the
    // next pass the controls follow the new configuration.
    case SetupRequest::Kind::SaveControls:
        break;
    // The Config tab's save touches no session state; when each saved setting
    // applies is the page's to say.
    case SetupRequest::Kind::SaveConfig:
        break;
    // Factory Reset. The session is claimed first, so nothing else is admitted
    // between the erase and the restart. A complete erase is never given back;
    // one that did not complete is: the bridge is partly erased, still runs,
    // and the user may confirm again (the erase is not a transaction). No
    // camera is sent anything; the active link ends with the restart.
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
