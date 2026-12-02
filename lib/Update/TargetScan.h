#pragma once

#include <stddef.h>
#include <stdint.h>

// Finds the hardware target a firmware image names in the upload stream: a
// fixed prefix, the name and a NUL. A Camera Bridge marker decides at once; a
// name behind ExpressLRS's prefix is held until a marker replaces it or the
// image ends, since a bridge image also carries its hardware's ExpressLRS
// identity. The prefix is matched over a sliding window, so a chunk boundary
// or a false start cannot hide it.

// One way an image may name its target, and the name this hardware's images
// carry.
struct TargetPattern
{
    // kPrefixBytes bytes, first not NUL, no graphic ASCII: it cannot begin
    // inside a name.
    const char *prefix;
    const char *name; // NUL-terminated
    bool expressLrs;  // an image named only this way starts ExpressLRS
};

class TargetScan
{
public:
    static const uint8_t kPatterns = 2;
    static const uint8_t kPrefixBytes = 4;
    // The longest name read.
    static const uint8_t kNameChars = 47;

    // `patterns` is not copied and outlives the scan.
    TargetScan(const TargetPattern *patterns, uint8_t count);

    // Before each image.
    void reset();

    void feed(const uint8_t *data, size_t len);

    // An ExpressLRS name is final only at the end of the image.
    bool found() const { return found_; }
    // "" when none was read.
    const char *name() const { return found_ ? name_ : ""; }
    // The name read is this hardware's for the prefix it was found behind.
    bool matches() const;
    // The name read is behind ExpressLRS's prefix and no bridge marker was
    // read.
    bool expressLrs() const { return found_ && patterns_[pattern_].expressLrs; }

private:
    void byte(uint8_t b);

    const TargetPattern *patterns_;
    uint8_t count_;
    uint32_t key_[kPatterns]; // each prefix as the window holds it
    uint32_t window_;         // the last kPrefixBytes bytes fed
    bool reading_;            // behind a prefix, reading a name
    uint8_t readPattern_;     // the prefix it is behind
    uint8_t readLen_;
    char read_[kNameChars + 1];
    bool found_;      // a name is held
    uint8_t pattern_; // the prefix the held name is behind
    char name_[kNameChars + 1];
};
