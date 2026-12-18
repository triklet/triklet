import {AssemblyError, FORMAT, assemble, uid} from './assemble.js';
import {byMakerThenName, fileSlug, imageChip, partsLayout} from './protocol.js';

const KIND = 'triklet-elrs';
const SCHEMA = 1;

export const DOMAINS = [
    {value: 0, name: 'AU 915'}, {value: 1, name: 'FCC 915'}, {value: 2, name: 'EU 868'}, {value: 3, name: 'IN 866'},
    {value: 4, name: 'AU 433'}, {value: 5, name: 'EU 433'}, {value: 6, name: 'US 433'},
    {value: 7, name: 'US 433 Wide'},
];

const VARIANT_NAMES = {FCC: 'FCC (outside the EU)', LBT: 'LBT (the EU: listen before talk)'};
export const variantName = (variant) => VARIANT_NAMES[variant] || variant;

export const noList = (problem) => ({releases: [], refused: [], problem});

export function parseIntegrated(doc) {
    if (!doc || doc.kind !== KIND || doc.schema !== SCHEMA || !Array.isArray(doc.releases)) {
        return noList('The list of receiver firmware is not one this page reads.');
    }
    const releases = [];
    const refused = [];
    for (const r of doc.releases) {
        if (r.assembly === FORMAT) releases.push(r);
        else refused.push({release: r.release, why: `assembled as ${r.assembly}, which this page cannot`});
    }
    return {releases, refused, problem: null};
}

export const releaseProducts = (release) => [...release.products].sort(byMakerThenName);

const METHODS = {fc: 'betaflight', uart: 'uart', wifi: 'wifi'};

export const pathProducts = (release, path) =>
    releaseProducts(release).filter((p) => (p.upload_methods || []).includes(METHODS[path]));

export const variantsOf = (product) => Object.keys(product.check).sort();

export const familyOf = (release, product, variant) =>
    release.families.find((f) => f.name === product.family && f.variant === variant) || null;

export function familyFacts(bytes, family) {
    const head = imageChip(bytes);
    if (head.problem) return head;
    if (!head.chip || head.chip.replace('-', '').toLowerCase() !== family.mcu) {
        return {problem: `This firmware declares chip id ${head.chipId}, not the ${family.mcu} its family is listed for.`};
    }
    return {chip: head.chip};
}

export function productImage(pick, options, discriminator) {
    let image;
    try {
        const {product} = pick;
        image = assemble({firmware: pick.firmware, productName: product.product_name, deviceName: product.device_name,
            options, layoutJson: pick.layoutJson, discriminator, priorTargetName: product.prior_target_name});
    } catch (e) {
        if (e instanceof AssemblyError) return {problem: e.message};
        throw e;
    }
    if (image.length > pick.family.app_slot) {
        return {problem: `The firmware is ${image.length} bytes; its app slot holds ${pick.family.app_slot}.`};
    }
    return {image};
}

export async function checkAssembly(pick, sha256hex) {
    const {release} = pick;
    const want = pick.product.check[pick.family.variant];
    if (!want) return {ok: false, text: `The list records no check of ${pick.product.product_name} in ${pick.family.variant}.`};
    const made = productImage(pick, release.default_options, release.check_discriminator);
    if (made.problem) return {ok: false, text: made.problem};
    const sha = await sha256hex(made.image);
    const ok = made.image.length === want.size && sha === want.sha256;
    return {ok, text: ok ? `assembly check: ${made.image.length} bytes, SHA-256 ${sha}, as the list records`
        : `assembly check: ${made.image.length} bytes, SHA-256 ${sha}; the list records ${want.size} bytes, ` +
          `SHA-256 ${want.sha256}`};
}

export function optionsFrom(form, defaults, takesDomain) {
    const options = {...defaults};
    if (form.phrase !== '') options.uid = uid(form.phrase);
    const wifi = String(form.wifiInterval).trim();
    if (wifi === '') delete options['wifi-on-interval'];
    else if (/^\d+$/.test(wifi) && Number(wifi) <= 86400) options['wifi-on-interval'] = Number(wifi);
    else return {problem: 'The Wi-Fi interval is a whole number of seconds, at most 86400, or empty for never.'};
    options['lock-on-first-connection'] = Boolean(form.lock);
    if (takesDomain) {
        const d = DOMAINS.find((x) => String(x.value) === String(form.domain));
        if (!d) return {problem: 'Choose the regulatory domain the receiver may transmit in.'};
        options.domain = d.value;
    }
    return {options};
}

export function remembered(form) {
    const {phrase, ...kept} = form;
    return kept;
}

export function discriminatorFrom(u32) {
    return (u32 >>> 0) || 1;
}

const BOOTLOADER_AT = {esp32: 0x1000, esp32c3: 0x0, esp32s3: 0x0};

export const otherParts = (family) => family.parts.filter((p) => p.file !== family.file);

export function installPlan(pick, image, data) {
    const {family, product} = pick;
    const sized = family.parts.map((p) => (p.file === family.file ? {...p, size: image.length} : p));
    const layout = partsLayout({product_name: product.product_name, parts: sized, file: family.file});
    if (layout.problem) return layout;
    const boot = layout.parts.find((p) => p.file.split('/').pop() === 'bootloader.bin');
    if (!boot || boot.address !== BOOTLOADER_AT[family.mcu]) {
        return {problem: `The firmware list does not put ${product.product_name}'s bootloader where an ` +
            `${family.mcu} starts from.`};
    }
    const parts = layout.parts.map((p) => ({file: p.file, address: p.address,
        data: p.file === family.file ? image : data.get(p.file)}));
    const missing = parts.find((p) => !p.data);
    if (missing) return {problem: `The page has no ${missing.file.split('/').pop()} for ${product.product_name}.`};
    return {parts};
}

export const wifiFileName = (pick) =>
    `triklet-elrs-${pick.release.release}-${fileSlug(pick.product.product_name)}-${pick.family.variant.toLowerCase()}.bin`;
