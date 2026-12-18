#pragma once

#include <stddef.h>
#include <stdint.h>

struct TargetPattern
{
    const char *prefix;
    const char *name;
    bool expressLrs;
};

class TargetScan
{
public:
    static const uint8_t kPatterns = 2;
    static const uint8_t kPrefixBytes = 4;
    static const uint8_t kNameChars = 47;

    TargetScan(const TargetPattern *patterns, uint8_t count);

    void reset();

    void feed(const uint8_t *data, size_t len);

    bool found() const { return found_; }
    const char *name() const { return found_ ? name_ : ""; }
    bool matches() const;
    bool expressLrs() const { return found_ && patterns_[pattern_].expressLrs; }

private:
    void byte(uint8_t b);

    const TargetPattern *patterns_;
    uint8_t count_;
    uint32_t key_[kPatterns];
    uint32_t window_;
    bool reading_;
    uint8_t readPattern_;
    uint8_t readLen_;
    char read_[kNameChars + 1];
    bool found_;
    uint8_t pattern_;
    char name_[kNameChars + 1];
};
