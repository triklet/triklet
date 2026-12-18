NOTE = ('an overlay that sets led_rgb to -1 and names a plain led is read as upstream reads it: '
        'the addressable LED absent, the plain LED the indicator')


def read_overlay(overlay):
    led = overlay.get('led')
    if overlay.get('led_rgb') == -1 and isinstance(led, int) and not isinstance(led, bool) and led >= 0:
        return dict(overlay, led_rgb=None)
    return overlay


def install(tm):
    original = tm.resolve_upstream

    def resolve_upstream(where, up, targets_json):
        product, name, layout, overlay, mcu, build = original(where, up, targets_json)
        return product, name, layout, read_overlay(overlay), mcu, build

    tm.resolve_upstream = resolve_upstream
    return original
