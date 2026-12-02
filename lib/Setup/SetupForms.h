#pragma once

#include <stdint.h>
#include <string.h>

#include "CamerasForm.h"
#include "SetupRequest.h"

// The page's other forms; into() fills a SetupRequest from a complete form.

// POST /api/config: booleans `send`, `camera`, `lazy` and the network `name`,
// all required.
class ConfigForm
{
public:
    ConfigForm();

    bool set(const char *key, const char *value);
    bool complete() const { return seen_ == kAll; }
    const ConfigFields &fields() const { return fields_; }
    void into(SetupRequest &req) const;

private:
    static const uint8_t kSend = 1u << 0;
    static const uint8_t kCamera = 1u << 1;
    static const uint8_t kLazy = 1u << 2;
    static const uint8_t kName = 1u << 3;
    static const uint8_t kAll = kSend | kCamera | kLazy | kName;

    // Marks the key seen when its value decoded.
    bool take(bool decoded, uint8_t bit);

    ConfigFields fields_;
    uint8_t seen_;
};

// One required key. Parse writes the value only when it decodes, and refuses
// nullptr.
template <typename T, bool (*Parse)(const char *, T &)>
class OneKeyForm
{
public:
    bool set(const char *key, const char *value)
    {
        if (key == nullptr || strcmp(key, key_) != 0 || !Parse(value, value_))
        {
            return false;
        }
        seen_ = true;
        return true;
    }

    bool complete() const { return seen_; }
    const T &value() const { return value_; }

protected:
    explicit OneKeyForm(const char *key)
        : key_(key), value_(), seen_(false) {}

private:
    const char *key_;
    T value_;
    bool seen_;
};

// POST /api/pair: `id`, the candidate's id from the snapshot.
struct PairForm : OneKeyForm<BleBond, parseBondId>
{
    PairForm()
        : OneKeyForm("id") {}
    void into(SetupRequest &req) const
    {
        req.kind = SetupRequest::Kind::Pair;
        req.bond = value();
    }
};

// POST /api/identify/start: `action`, the card that asked.
struct IdentifyForm : OneKeyForm<ControlAction, parseControlAction>
{
    IdentifyForm()
        : OneKeyForm("action") {}
    void into(SetupRequest &req) const
    {
        req.kind = SetupRequest::Kind::IdentifyStart;
        req.action = value();
    }
};

// POST /api/cameras/remove: `slot`, the card's, 1..8.
struct RemoveForm : OneKeyForm<uint8_t, parseCameraSlot>
{
    RemoveForm()
        : OneKeyForm("slot") {}
    void into(SetupRequest &req) const
    {
        req.kind = SetupRequest::Kind::RemoveCamera;
        req.slot = value();
    }
};
