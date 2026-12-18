# targetgen

Generates triklet target files for every receiver in an ExpressLRS release.

It is separate from the project code. It imports the project's target compiler
(`scripts/target_model.py`) so a generated target is derived by the same rules as a
hand-written one, and it writes only into its own workspace. It never writes the
project's `targets/`, `include/` or `platformio.ini`.

A generated target is **buildable**: the compiler resolved it with no judgement
left to a person. It is not **supported**: support means the hardware was
qualified on a board, and nothing here claims it.

## Use

Pick a short workspace path on Windows if you will build (`C:/cbgen`); PlatformIO
library installs fail on deep paths.

```bash
# 1. Fetch the whole receiver catalogue of the project's pinned release into the
#    workspace, hashed. --artifact takes a local firmware.zip (the Configurator's
#    cache) in place of the download; it must match the pinned hash.
python targetgen/targetgen.py --workspace C:/cbgen fetch

# 2. One target file per image, the catalogue and the report.
python targetgen/targetgen.py --workspace C:/cbgen generate

# 3. The project's own product-mapped targets against the generated ones.
python targetgen/targetgen.py --workspace C:/cbgen compare

# 4. Build images from a staged copy of the project. One PlatformIO at a time.
python targetgen/targetgen.py --workspace C:/cbgen build betafpv.rx_2400.superd bayckrc.rx_2400.rr2
```

`generate --proposed` applies two proposed rule rows the compiler does not yet
hold, and labels everything it writes as such. Antenna control low is written into each target
file as a quiescence override, with its reason. The ESP32-S3 BLE levels have no
extension to travel in, so they are applied to the compiler in memory. `generate --identity product` gives every product its own identity instead
of one per image. `build` always compiles with the project compiler as it stands,
so an ESP32-S3 target generated under `--proposed` does not build.

## What it writes

| Path in the workspace | What |
| --- | --- |
| `targets/upstream/elrs-<release>/`, `.cache/elrs-<release>/` | the manifest, and every receiver layout, `targets.json`, the partition tables and the build definitions it hashes; the compiler verifies them on every run |
| `targets/<identity>.json` | one target file per image |
| `targets/provenance/`, `include/generated/` | what the project's `gen_target.py` would write for those files |
| `catalogue.json` | vendor, product, image; and for a product with no image, why |
| `report.md` | the images, the products behind each, and every refusal by reason |
| `stage/`, `images/` | the staged project copy, and per image its build log and a directory laid out as an ExpressLRS release's firmware: `firmware.bin` (the app, which every update takes), `bootloader.bin`, `partitions.bin` and `boot_app0.bin`, with `parts.json` naming each one's offset as the platform reported it, and `firmware.full.bin`, the platform's merge of them all from 0x0 (it blanks NVS). The merge is kept only if it is exactly those parts at those offsets, over the target's partition table. The stage has no git history, so `build` reads the commit from the project and hands it to the staged build; an image names the commit it came from, with `+` for a modified tree |

## The rules it applies

- **The unit of a build is the resolved hardware.** A product's overlay is applied
  to its layout, then the compiler derives the target. Two products share an image
  when the generated header's values, the board, the clock and the flash geometry
  are all equal.
- **An image is named for what its products share**: the layout, or the product
  when there is one. Two images of one layout each take four digits of a digest of
  their hardware: the layout fields the compiler read, after the overlay (it notes
  each one it asks about, `Target.inputs`), and the chip, firmware family, board,
  clock, flash geometry and extensions. Not of
  the header, so a name moves neither when the catalogue does nor when the
  compiler derives one more value, as an ExpressLRS target keeps the name its
  flashers compare across releases. The catalogue records both digests.
- **Nothing is decided here.** A product is refused with the compiler's own
  reason. The generator adds four of its own. Three state early what the
  compiler would say less clearly: a platform it has no semantics for, a chip
  with no BLE, a product with no layout. The fourth is a pin an overlay sets to
  `-1`, which upstream reads as unset and the compiler reads as a GPIO.
- **One overlay is read as upstream reads it**: an overlay
  that sets `led_rgb` to `-1` and names a plain `led` has no addressable LED, and
  the plain LED is its indicator. `reading.py` holds the rule. `generate` installs
  it over the compiler in memory, and `build` copies it into the stage and
  installs it over the staged compiler, so both read the overlay alike. Every
  other `-1`, `power_rxen` included, is refused.
- **One default is supplied**: the drive level of an addressable LED, 48 of 255,
  the level both benched targets use. The ExpressLRS model does not carry it.
- **The project's own boards are taken as they stand.** A dedicated target
  (a board that never shipped with ExpressLRS, such as the ESP32-C3
  Super Mini) is in no release's catalogue, so `generate` reads it from the
  project's `targets/`, file and partition table unchanged. One that resolves
  with nothing ineligible is an image of its own under its own identity; any
  other is listed with its reason and leaves nothing for `build`. Each is a
  product of the manufacturer **Generic** (`generic.dedicated.<identity>`), and
  one described against another ExpressLRS release is refused. ELRS-derived
  project targets are the release's to yield, and are not read. `build` builds
  such a board from the generator's own env, as every image; a project env of
  the same name is renamed `<identity>_project` in the stage.
- **The first install follows from the hardware.** A manifest entry's
  `first_install` is `passthrough` for an image with an ExpressLRS hardware name,
  whose resident ExpressLRS stub writes it through the FC, and `usb` for one
  without, which never carried ExpressLRS. Every later
  update goes through the FC.

## The integrated product

triklet inside an ExpressLRS receiver (the triklet-elrs fork) is published per
ExpressLRS release, for the web flasher's version select (`integrated.py`):

```bash
python targetgen.py --workspace "$CB_GEN" fetch          # every variant's partition table too
python targetgen.py --workspace "$CB_GEN" families       # families.json: families, products, refusals
python targetgen.py --workspace "$CB_GEN" family-build --fork <triklet-elrs>   # on the VM
python targetgen.py --workspace "$CB_GEN" integrated [--fork <triklet-elrs>]   # integrated/integrated.json
```

- **One binary per family and regulatory variant**, as ExpressLRS releases its
  own. The variants and their build flags are `regulatory.json`, transcribed from
  the release workflow; a family whose variants are not the ones its release
  ships is refused. The env is `<firmware>_TRIKLET_via_UART`; the build runs
  with no input, since ExpressLRS's asks for a product on a terminal.
- **A product is integrated** when its platform carries BLE, it names a layout,
  and the layout (with its overlay) drives no SPI video transmitter. It carries its
  `upload_methods` from the release's `targets.json`, so each of the page's paths
  lists the products upstream flashes that way.
- **A family is published** only if it names the stock family's target
  (`UNIFIED_..._RX`) exactly once behind ExpressLRS's prefix, carries triklet's
  mark (`TKHWT`, what its CRSF device info sends and the page verifies a write
  by), and its partition table is the release's. Its build's own trailer is cut: the page appends the
  product's. Parts go where ExpressLRS's own flasher writes them.
- **Every product is checked once** with the default options (ExpressLRS's
  own: Wi-Fi after 60 s, 420000 baud, lock on first connection) and
  discriminator 1, by `assemble.py`, a port of upstream's `appendToFirmware`
  (GPL-3.0): it must fit the app slot and read back as the product. Its size and
  SHA-256 go in the manifest, for the page to check its own assembly against
  before it writes. With `--fork`, each must also equal upstream's own
  `appendToFirmware`, byte for byte.
- **A product's layout is published as its block**: the layout with the
  product's overlay applied, written as upstream writes it, under
  `layouts/<sha8>.json`. The page pads it to 2048 bytes; it never re-encodes a
  layout, so the only JSON it writes is the options'.
- **The page's port is held to this one.** `assemble_vectors.py` writes
  `web-flasher/test/assemble_vectors.json` from `assemble.py`: invented firmware
  and layouts, every option, escapes, cut names, Unicode-digit phrases,
  refusals. `assemble.js` must reproduce each; the suite fails while the
  committed file is stale.
- `integrated.json` keeps every release published to the workspace, newest
  first; `manifest.json` (the standalone images) is untouched.

## Tests

```bash
python -m unittest discover -s targetgen -p "test_*.py"
```

Hermetic: each test builds a small release in a temporary workspace from the
project's pinned files (its `.cache/`, fetched once if empty).

`test_integrated.py` also compares `assemble.py` with upstream's
`appendToFirmware` and `generateUID`, on its own case and on every vector the page is tested
against, where a triklet-elrs checkout is found (`TRIKLET_ELRS`), and skips that
one test, saying so, where none is.
