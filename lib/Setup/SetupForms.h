#pragma once

#include <stdint.h>
#include <string.h>

#include "CamerasForm.h"
#include "SetupRequest.h"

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

    bool take(bool decoded, uint8_t bit);

    ConfigFields fields_;
    uint8_t seen_;
};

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
