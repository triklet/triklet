"""How the generator reads a product's overlay, over the project's target compiler.

Upstream's loader starts every pin at -1, "unset" (hardware_ClearAllFields in
src/lib/OPTIONS/hardware.cpp), and an overlay writes -1 to take a layout's pin
away. The project compiler reads that -1 as GPIO -1, so the generator reads
one case as upstream does:

    an overlay that takes the addressable LED away (led_rgb: -1) and names a
    plain LED in its place (led: a pin).

The product then has the plain single-colour indicator the compiler already
derives from `led`. The -1 is handed to the compiler as a null, which the
compiler already reads as an absent field (its overlay merge). Every other -1,
including power_rxen, is left as it is and refused.

Standalone and stdlib-only: `build` copies this file into the staged project's
scripts/ and installs it over the staged compiler, so a staged build reads the
overlay exactly as `generate` did.
"""

NOTE = ('an overlay that sets led_rgb to -1 and names a plain led is read as upstream reads it: '
        'the addressable LED absent, the plain LED the indicator')


def read_overlay(overlay):
    """The overlay with the one -1 the generator reads as absent made a null;
    any other overlay unchanged."""
    led = overlay.get('led')
    if overlay.get('led_rgb') == -1 and isinstance(led, int) and not isinstance(led, bool) and led >= 0:
        return dict(overlay, led_rgb=None)
    return overlay


def install(tm):
    """Wrap the compiler's product lookup so every overlay it resolves is read by
    read_overlay. Returns the original, for the caller to put back."""
    original = tm.resolve_upstream

    def resolve_upstream(where, up, targets_json):
        product, name, layout, overlay, mcu, build = original(where, up, targets_json)
        return product, name, layout, read_overlay(overlay), mcu, build

    tm.resolve_upstream = resolve_upstream
    return original
