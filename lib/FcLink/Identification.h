#pragma once

#include <stdint.h>

#include "FcState.h"

class Identification
{
public:
    static const uint32_t kCompletionMs = 2000;

    enum class Answer : uint8_t
    {
        ApiVersion,
        Variant,
        Version,
    };

    explicit Identification(const FcVersionFloors &floors);

    void beginAttempt(uint32_t now);

    Answer beginRequest(uint32_t now);

    void requestFailed();

    void onApiVersion(uint8_t apiMajor, uint8_t apiMinor);
    void onVariant(const char fourcc[4]);
    void onVersion(uint8_t major, uint8_t minor, uint8_t patch);

    void tick(uint32_t now);

    void redetected();

    FcState state() const { return state_; }
    FcVariant variant() const { return variant_; }
    FcVersion version() const { return version_; }

    uint8_t apiMajor() const { return apiMajor_; }
    uint8_t apiMinor() const { return apiMinor_; }

    bool complete() const { return haveApi_ && haveVariant_ && haveVersion_; }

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
