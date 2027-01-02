import assert from 'node:assert/strict'
import { decodeShareCode, decodeShareCodes } from '../src/core/shareCodec.ts'
import {
  captureSnapshotPreset,
  composePresetPayload,
  defaultPictureSlotValues,
  defaultPresets,
  defaultSharedValues,
  encodeShareCode,
  encodeShareText,
  exportPresetsJson,
  formatShareText,
  importPresetsJsonInto,
  importShareCodesInto,
  keyOptionGroup,
  pruneInactiveSharedSubkeys,
  sanitizePresetForExport,
} from '../src/core/presetEngine.ts'
import { createDefaultMonitorState, effectiveHdr } from '../src/types/monitor.ts'

let passed = 0
function check(cond, msg) {
  assert.ok(cond, msg)
  passed++
}

// 1. Exact cross-platform golden vector (bit-for-bit identical to C++ CoreTests.cpp & Swift main.swift)
const golden = {
  id: 'secret_id',
  name: '夜间护眼',
  systemHdr: 'sdr',
  options: {
    picture: true,
    displaySync: false,
    gameTools: false,
    screenLight: true,
    audio: false,
    inputSource: false,
  },
  sdr: {
    picture_mode: 14,
    backlight: 22,
    color_temp: 3,
    red_gain: 1020,
    green_gain: 1000,
    blue_gain: 950,
    local_dimming: 1,
    gamut: 3,
    hdr_tone_mapping: 1, // MUST be stripped from SDR slot
  },
  hdr: {
    picture_mode: 18,
    backlight: 40,
    local_dimming: 2,
    hdr_tone_mapping: 0,
  },
  shared: {
    light_mode: 0,
    light_brightness: 4,
    light_temp: 2,
    volume: 55, // audio=false -> MUST be stripped
  },
}

const expectedGolden = 'GPROU:EQMECQzlpJzpl7TmiqTnnLwHAxYJAwr8BwvoBwy2Bw0BEwMBAygDKwAsBC0Cjwk'
const encoded = encodeShareCode(golden, '32u_2026', 4)
check(encoded === expectedGolden, `golden mismatch: ${encoded}`)
check(encoded.length <= 80, 'golden share code is compact')

const prose = decodeShareCode(`我的32U调色作业：${encoded} 亲测很护眼！`)
check(prose.result !== null, 'prose decoded')
check(prose.result.meta.sourceModel === '32u_2026', 'golden model')
check(prose.result.meta.sourceOsMajor === 4, 'golden osMajor')
check(!prose.result.meta.unknownSourceModel, 'golden not unknown')
check(prose.result.preset.name === '夜间护眼', 'golden name')
check(prose.result.preset.systemHdr === 'sdr', 'golden systemHdr')
check(prose.result.preset.sdr.red_gain === 1020, 'golden red_gain')
check(prose.result.preset.sdr.contrast === 50, 'defaults expanded for SDR contrast')
check(prose.result.preset.sdr.hdr_tone_mapping === undefined, 'hdr_tone_mapping stripped from SDR')
check(prose.result.preset.hdr.backlight === 40, 'HDR backlight preserved')
check(prose.result.preset.hdr.red_gain === undefined, 'HDR does not leak RGB gains')
check(prose.result.preset.shared.light_mode === 0 && prose.result.preset.shared.light_brightness === 4 && prose.result.preset.shared.light_temp === 2, 'lighting branch sub-keys restored')
check(prose.result.preset.shared.light_color === undefined, 'inactive light_color not injected')
check(prose.result.preset.shared.volume === undefined, 'disabled audio group stripped')

// 2. Wrapped & corrupted checks
const wrapped = encoded.slice(0, 28) + '\r\n  ' + encoded.slice(28)
check(decodeShareCode(`看这里：\n${wrapped}\n结束`).result?.preset.name === '夜间护眼', 'wrapped decoded')
const mutatedCrc = encoded.slice(0, -2) + (encoded[encoded.length - 2] === 'k' ? 'l' : 'k') + encoded.slice(-1)
check(decodeShareCode(mutatedCrc).result === null, 'mutated CRC rejected')
check(decodeShareCode('普通文本').error === '未找到 GPROU: 分享码', 'missing prefix error')

// 3. Future key, future TLV, unknown future model, future binary version
const futureKey = decodeShareCode('GPROU:EAMECQzlpJzpl7TmiqTnnLwDAQ4DFsgqAAErAMyH')
check(futureKey.result?.meta.sourceModel === '32u_2026' && futureKey.result?.meta.sourceOsMajor === 4, 'future key meta')
check(futureKey.result?.preset.sdr.backlight === 22 && futureKey.result?.preset.shared.light_mode === 0, 'future key skipped cleanly')

const futureTlv = decodeShareCode('GPROU:GQMECQzlpJzpl7TmiqTnnLwCAQ4DFgABKwABBG5vdGUCAgECIXs')
check(futureTlv.result !== null, 'future TLV decoded')
check(futureTlv.result.preset.systemHdr === 'sdr' && futureTlv.result.preset.sdr.backlight === 22, 'future TLV fields preserved')

const unknownModelCode = 'GPROU:EGMFCQzmnKrmnaXmnLrlnosCAQ4DFgABKwAgXw'
const unkDecoded = decodeShareCode(unknownModelCode)
check(unkDecoded.result?.meta.sourceModel === 'auto' && unkDecoded.result?.meta.unknownSourceModel && unkDecoded.result?.meta.sourceOsMajor === 5, 'unknown future model meta')

const futureVer = decodeShareCode('GPROU:IAMEAQAAAAA-JA')
check(futureVer.result === null && futureVer.error.includes('版本较新'), 'future version rejected cleanly')

// 4. Batch decode, black_stretch in gameTools & capability filtering
check(keyOptionGroup('black_stretch') === 'gameTools', 'black_stretch grouped under gameTools')
const office = {
  id: 'o2',
  name: '日常办公',
  systemHdr: 'unchanged',
  options: { picture: true, displaySync: false, gameTools: true, screenLight: false, audio: false, inputSource: false },
  sdr: { picture_mode: 14, backlight: 45 },
  hdr: {},
  shared: { black_stretch: 2, game_timer: 60 },
}
const code2 = encodeShareCode(office, '32u_2026', 4)
const batch = decodeShareCodes(`办公：${code2}\n观影：${encoded}`)
check(batch.results.length === 2, 'batch decoded 2 presets')

const base = defaultPresets('32u_2026')
// v1.4.0 FULLSTATE on a 27U 2026 in HDR Movie, including the old companion's false flag.
{
  const state = { ...createDefaultMonitorState(), pictureMode: 17, pictureScenario: 0, isHdr: false }
  const movie = defaultPresets('27u_2026').find(p => p.id === 'cinema')
  const payload = composePresetPayload(movie, effectiveHdr(state), '27u_2026')
  check(payload.picture_mode === 17 && payload.backlight === 100, 'custom HDR movie selects the HDR slot')
  check(!effectiveHdr({ ...state, pictureMode: 14 }), 'custom SDR remains SDR')
  check(effectiveHdr({ ...state, pictureScenario: -1 }), 'missing scene falls back to mode')
  check(!effectiveHdr({ ...state, pictureScenario: 14 }), 'explicit SDR scene takes priority')
  check(effectiveHdr({ ...state, pictureScenario: 17, pictureMode: 14 }), 'explicit HDR scene takes priority')
  check(effectiveHdr({ ...state, pictureMode: 14, isHdr: true }), 'positive companion flag still wins')
}
const imp = importShareCodesInto(base, `${code2} ${encoded}`, '27u_2025', 3)
check(imp.result.ok && imp.result.importedIds.length === 2, 'batch imported 2')
check(imp.result.modelMismatch && imp.result.sourceModel === '32u_2026', 'batch model mismatch')
check(imp.result.osMismatch && imp.result.sourceOsMajor === 4, 'batch os mismatch')
check(imp.result.droppedUnsupportedKeys >= 5, 'unsupported 32U keys dropped on 27U 2025')
check(imp.result.importedNames[0] === '日常办公 (2)' && imp.result.importedNames[1] === '夜间护眼 (2)', 'deduplicated names')

const batchStore1 = importShareCodesInto(base, `办公：${code2}\n观影：${encoded}`, '32u_2026', 4)
const firstImp = batchStore1.nextPresets.find((p) => p.id === batchStore1.result.importedIds[0])
check(firstImp?.sdr.black_stretch === undefined && firstImp?.shared.black_stretch === 2, 'black_stretch lives in shared after share-code import')

// 5. JSON export/import with sourceOs & unknown model
const expJson = exportPresetsJson(base, '32u_2026', 4)
check(expJson.includes('"sourceOs": "OS4"') && !expJson.includes('hotkey'), 'export includes sourceOs')
const unkImp = importPresetsJsonInto(
  base,
  JSON.stringify({
    format: 'gpro-presets',
    version: 2,
    sourceModel: '40u_2027',
    sourceOs: 5,
    presets: [{ name: '未来预设', systemHdr: 'unchanged', options: { picture: true }, sdr: { picture_mode: 14, backlight: 50 }, hdr: {}, shared: {} }],
  }),
  '27u_2025',
  3,
)
check(unkImp.result.ok && unkImp.result.unknownSourceModel && unkImp.result.modelMismatch && unkImp.result.osMismatch && unkImp.result.sourceOsMajor === 5, 'unknown JSON model & int sourceOs')

// 6. Real user 日常办公 scenario (32U, OS3, ForceSdr, dual slots kept)
const userOffice = {
  id: 'user_office',
  name: '日常办公',
  systemHdr: 'sdr',
  options: { picture: true, displaySync: true, gameTools: false, screenLight: false, audio: false, inputSource: false },
  sdr: {
    picture_mode: 10, light_sensor: 1, backlight: 34, black_level: 50,
    contrast: 50, saturation: 50, hue: 50, sharpness: 0, color_temp: 1,
    local_dimming: 1, dynamic_definition: 0, memc: 0, response_time: 2, gamut: 3,
  },
  hdr: {
    picture_mode: 18, light_sensor: 0, backlight: 65, black_level: 50,
    contrast: 50, saturation: 50, hue: 50, sharpness: 1, color_temp: 1,
    local_dimming: 2, hdr_tone_mapping: 0, dynamic_definition: 0, memc: 0, response_time: 2, gamut: 0,
  },
  shared: { freesync: 1, mode_320: 0 },
}
const userCode = encodeShareCode(userOffice, '32u_2026', 3)
check(userCode === 'GPROU:EQMDAwzml6XluLjlip7lhawFAQoCAQMiDQETAwIDQQgBASEBpP8', `user office vector mismatch: ${userCode}`)
const userDec = decodeShareCode(userCode).result?.preset
check(userDec !== undefined && userDec.sdr.backlight === 34 && userDec.hdr.backlight === 65 && userDec.hdr.sharpness === 1 && userDec.shared.freesync === 1, 'user office round-trips losslessly')

// 7. All-default 5-group preset compresses tightly (<= 40 chars)
const fiveOpts = { picture: true, displaySync: true, gameTools: true, screenLight: true, audio: true, inputSource: false }
const all5 = {
  id: 'all5',
  name: '极简',
  systemHdr: 'unchanged',
  options: fiveOpts,
  sdr: defaultPictureSlotValues('32u_2026', false),
  hdr: defaultPictureSlotValues('32u_2026', true),
  shared: { ...defaultSharedValues('32u_2026', fiveOpts), black_stretch: 3, freesync: 1 },
}
const all5Code = encodeShareCode(all5, '32u_2026', 4)
check(all5Code.length <= 40, `all5 preset should compress <= 40 chars (got ${all5Code.length})`)
const all5Dec = decodeShareCode(all5Code).result?.preset
check(all5Dec?.shared.black_stretch === 3 && all5Dec?.shared.freesync === 1 && all5Dec?.shared.volume === 20 && all5Dec?.shared.light_mode === 4 && all5Dec?.shared.light_brightness === undefined, 'all5 defaults restored')
check(all5Dec?.sdr.backlight === 50 && all5Dec?.hdr.backlight === 80 && all5Dec?.sdr.dynamic_definition === 0, 'all5 picture defaults restored')

// 8. Branching sub-key pruning rules
const lightOff = {
  id: 'lm4', name: '关灯', systemHdr: 'unchanged',
  options: { picture: false, displaySync: false, gameTools: false, screenLight: true, audio: false, inputSource: false },
  sdr: {}, hdr: {}, shared: { light_mode: 4, light_brightness: 10, light_temp: 1, light_color: 2 },
}
const lightOffClean = sanitizePresetForExport(lightOff, '32u_2026')
check(lightOffClean.shared.light_mode === 4 && Object.keys(lightOffClean.shared).length === 1, 'light_mode=4 strips all sub-keys')
const decOff = decodeShareCode(encodeShareCode(lightOff, '32u_2026')).result?.preset
check(decOff?.shared.light_mode === 4 && decOff?.shared.light_brightness === undefined && decOff?.shared.light_temp === undefined && decOff?.shared.light_color === undefined, 'light_mode=4 decode omits sub-keys')

const lightSolid = {
  id: 'lm2', name: '纯色', systemHdr: 'unchanged',
  options: { picture: false, displaySync: false, gameTools: false, screenLight: true, audio: false, inputSource: false },
  sdr: {}, hdr: {}, shared: { light_mode: 2, light_brightness: 7, light_temp: 1, light_color: 3 },
}
const lightSolidClean = sanitizePresetForExport(lightSolid, '32u_2026')
check(lightSolidClean.shared.light_brightness === 7 && lightSolidClean.shared.light_color === 3 && lightSolidClean.shared.light_temp === undefined, 'light_mode=2 keeps brightness+color only')

const backOff = { back_light_mode: 0, back_light_color: 5 }
pruneInactiveSharedSubkeys(backOff)
check(backOff.back_light_color === undefined, 'back_light_mode=0 strips back_light_color')

const backBreathe = {
  id: 'blm2', name: '背灯呼吸', systemHdr: 'unchanged',
  options: { picture: false, displaySync: false, gameTools: false, screenLight: true, audio: false, inputSource: false },
  sdr: {}, hdr: {}, shared: { back_light_mode: 2, back_light_color: 5 },
}
const decBack = decodeShareCode(encodeShareCode(backBreathe, '27u_2025')).result?.preset
check(decBack?.shared.back_light_mode === 2 && decBack?.shared.back_light_color === 5, 'back_light_mode=2 preserves back_light_color')

// 9. Share text prefix labels & zero-drop same-model round-trip
const base25 = defaultPresets('27u_2025')
const fps25Preset = base25.find((p) => p.id === 'fps')
const fpsShareText25 = encodeShareText(fps25Preset, '27u_2025', 0)
check(fpsShareText25.startsWith('【Redmi G Pro 27U (2025) · FPS 竞技】 GPROU:'), '27U 2025 share text label')
check(formatShareText('FPS 竞技', code2, 'auto').startsWith('【FPS 竞技】 GPROU:'), 'auto model share text label')
const ri25 = importShareCodesInto(base25, fpsShareText25, '27u_2025', 0)
check(ri25.result.ok && ri25.result.droppedUnsupportedKeys === 0 && !ri25.result.modelMismatch, '27U 2025 share text round-trip has zero drops')

// 10. Dual-slot captureSnapshotPreset & composePresetPayload cross-model filtering
const fullState = {
  ...createDefaultMonitorState(),
  pictureMode: 14,
  backlight: 60,
  dynamicDefinition: 1,
  blackStretch: 2,
  fpsCounter: 2,
  fpsCounterLegacy: 1,
  stopwatch: 1,
  gameTimer: 60,
  lightMode: 1,
  backLightMode: 2,
  backLightColor: 5,
  source: 30,
  soundOutput: 8,
}
const allOpts = { picture: true, displaySync: true, gameTools: true, screenLight: true, audio: true, inputSource: true }
const cap25 = captureSnapshotPreset(base25, '25快照', fullState, false, allOpts, '27u_2025')
check(cap25.sdr.dynamic_definition === undefined && cap25.shared.black_stretch === undefined && cap25.shared.light_mode === undefined, '27U 2025 capture strips 32U keys')
check(cap25.shared.fps_counter_legacy === 1 && cap25.shared.back_light_mode === 2 && cap25.shared.back_light_color === 5, '27U 2025 capture keeps legacy FPS & back light')
check(cap25.hdr.picture_mode === 18 && cap25.hdr.backlight === 80 && cap25.hdr.dynamic_definition === undefined, '27U 2025 dual-slot fills HDR defaults')

const cap32 = captureSnapshotPreset(base, '32快照', fullState, false, allOpts, '32u_2026')
check(cap32.sdr.dynamic_definition === 1 && cap32.sdr.black_stretch === undefined && cap32.shared.black_stretch === 2, '32U 2026 capture puts black_stretch in shared')
check(cap32.shared.fps_counter_legacy === undefined && cap32.shared.back_light_mode === undefined && cap32.hdr.dynamic_definition === 0, '32U 2026 capture strips 25-model keys and fills HDR defaults')

const dualLegacy = {
  id: 'dl', name: '混合', systemHdr: 'unchanged',
  options: { picture: true, displaySync: false, gameTools: true, screenLight: true, audio: false, inputSource: false },
  sdr: { picture_mode: 14, backlight: 50 }, hdr: {},
  shared: { light_mode: 1, back_light_mode: 2, back_light_color: 5, fps_counter: 1, fps_counter_legacy: 1 },
}
const p32 = composePresetPayload(dualLegacy, false, '32u_2026')
check(p32.light_mode === 1 && p32.fps_counter === 1 && p32.back_light_mode === undefined && p32.fps_counter_legacy === undefined, 'composePresetPayload filters for 32U')
const p25 = composePresetPayload(dualLegacy, false, '27u_2025')
check(p25.back_light_mode === 2 && p25.fps_counter_legacy === 1 && p25.light_mode === undefined && p25.fps_counter === undefined, 'composePresetPayload filters for 27U 2025')

// 11. Model-aware defaultPresets alignment (32U 2026, 27U 2025, auto)
for (const p of base) {
  check(p.sdr.sharpness === 0 && p.hdr.sharpness === 0, `32U default ${p.id} sharpness == 0`)
  check(p.shared.back_light_mode === undefined && p.shared.fps_counter_legacy === undefined, `32U default ${p.id} omits 25-model keys`)
  const sc = encodeShareCode(p, '32u_2026', 4)
  const ri = importShareCodesInto([], sc, '32u_2026', 4)
  check(ri.result.ok && ri.result.droppedUnsupportedKeys === 0, `32U default ${p.id} round-trips cleanly`)
}
check(base.find((p) => p.id === 'fps')?.hdr.picture_mode === 16, '32U fps HDR picture_mode == 16')
check(base.find((p) => p.id === 'cinema')?.sdr.picture_mode === 9 && base.find((p) => p.id === 'cinema')?.hdr.picture_mode === 17, '32U cinema picture modes fixed (9/17)')
check(base.find((p) => p.id === 'office')?.shared.light_color === undefined && base.find((p) => p.id === 'night')?.systemHdr === 'unchanged', '32U office/night aligned')

for (const p of base25) {
  check(p.sdr.sharpness === 0 && p.hdr.sharpness === 0, `27U 2025 default ${p.id} sharpness == 0`)
  check(p.sdr.dynamic_definition === undefined && p.shared.black_stretch === undefined && p.shared.light_mode === undefined, `27U 2025 default ${p.id} omits 32U keys`)
}
check(fps25Preset?.shared.fps_counter_legacy === 1 && fps25Preset?.shared.back_light_mode === 5 && fps25Preset?.shared.back_light_color === undefined, '27U 2025 fps aligned')
check(base25.find((p) => p.id === 'night')?.shared.back_light_mode === 1 && base25.find((p) => p.id === 'night')?.shared.back_light_color === 6, '27U 2025 night aligned')

const baseAuto = defaultPresets('auto')
for (const p of baseAuto) {
  check(p.sdr.dynamic_definition === undefined && p.shared.black_stretch === undefined && p.shared.fps_counter === undefined && p.shared.fps_counter_legacy === undefined && p.shared.light_mode === undefined && p.shared.back_light_mode === undefined, `auto default ${p.id} omits model-specific keys`)
}

// 12. Payload composition (SDR vs HDR slot & option group gating)
const night = base.find((p) => p.id === 'night')
const sdrPayload = composePresetPayload(night, false, '32u_2026')
const hdrPayload = composePresetPayload(night, true, '32u_2026')
check(sdrPayload.backlight === 18 && sdrPayload.light_mode === 0 && sdrPayload.volume === undefined, 'SDR payload respects option groups')
check(hdrPayload.backlight === 30 && hdrPayload.picture_mode === 18, 'HDR payload uses HDR slot')

console.log(`ALL WEB SHARE-CODEC TESTS PASSED (${passed} assertions)`)
