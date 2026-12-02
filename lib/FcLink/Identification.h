#pragma once

#include <stdint.h>

#include "FcState.h"

// Identification and the version floor. FcLink feeds the decoded answers in, so
// this has no transport.

class Identification
{
public:
    // No complete identity within this enters NotIdentified. Wall clock,
    // independent of the MSP deadline.
    static const uint32_t kCompletionMs = 2000;

    enum class Answer : uint8_t
    {
        ApiVersion,
        Variant,
        Version,
    };

    explicit Identification(const FcVersionFloors &floors);

    // The clock starts at the first call; later calls do not restart it.
    void beginAttempt(uint32_t now);

    // The answer to ask for now, beginning a sequence when none is in progress.
    Answer beginRequest(uint32_t now);

    // Terminated without an answer; restarts the sequence.
    void requestFailed();

    void onApiVersion(uint8_t apiMajor, uint8_t apiMinor);
    void onVariant(const char fourcc[4]);
    void onVersion(uint8_t major, uint8_t minor, uint8_t patch);

    void tick(uint32_t now);

    // An FC that reboots is re-identified from nothing.
    void redetected();

    FcState state() const { return state_; }
    FcVariant variant() const { return variant_; }
    FcVersion version() const { return version_; }

    uint8_t apiMajor() const { return apiMajor_; }
    uint8_t apiMinor() const { return apiMinor_; }

    bool complete() const { return haveApi_ && haveVariant_ && haveVersion_; }

    // Control also needs the capability probe and startup qualification.
    bool identificationPermitsControl() const { return state_ == FcState::Supported; }

    const FcVersionFloors &floors() const { return floors_; }

private:
    void resolve();

    FcState state_;
    FcVariant variant_;
    FcVersion version_;
    uint8_t apiMajor_;
    uint8_t apiMinor_;

    bool haveApi_;
    bool haveVariant_;
    bool haveVersion_;

    bool clockRunning_;
    uint32_t startedAt_;

    FcVersionFloors floors_;
};
