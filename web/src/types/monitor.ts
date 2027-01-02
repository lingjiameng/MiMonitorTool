export type MonitorModel = 'auto' | '27u_2025' | '27u_2026' | '32u_2026'

export type SystemHdrAction = 'unchanged' | 'sdr' | 'hdr'

export interface MonitorCapabilities {
  hasUsbC: boolean
  hasEarc: boolean
  hasGameTimer: boolean
  hasStopwatch: boolean
  fpsBinaryOnly: boolean
  hasBackRgbLight: boolean
  hasDynamicDefinition: boolean
  hasBlackStretch: boolean
}

export interface MonitorState {
  source: number
  volume: number
  volumeMax: number
  backlight: number
  muted: boolean
  screenOff: boolean
  isHdr: boolean

  pictureMode: number
  pictureScenario: number
  lightSensor: number
  blackLevel: number
  contrast: number
  saturation: number
  hue: number
  sharpness: number
  colorTemp: number
  redGain: number
  greenGain: number
  blueGain: number
  localDimming: number
  hdrToneMapping: number
  dynamicDefinition: number
  blackStretch: number
  memc: number
  responseTime: number
  gamut: number

  freesync: number
  mode320: number

  crosshair: number
  dynamicCrosshair: number
  sniperScope: number
  sniperNight: number
  fpsCounter: number
  fpsCounterLegacy: number
  stopwatch: number
  gameTimer: number

  lightMode: number
  lightBrightness: number
  lightTemp: number
  lightColor: number

  backLightMode: number
  backLightColor: number

  soundOutput: number

  productModel: string
  deviceCode: string
  marketName: string
  modelId: string
  osMajor: number
  fullStateLoaded: boolean
}

export interface PresetOptions {
  picture: boolean
  displaySync: boolean
  gameTools: boolean
  screenLight: boolean
  audio: boolean
  inputSource: boolean
}

export interface PresetGroup {
  id: string
  name: string
  showInQuickPanel?: boolean
  systemHdr: SystemHdrAction
  options: PresetOptions
  sdr: Record<string, number>
  hdr: Record<string, number>
  shared: Record<string, number>
}

export interface PresetDocument {
  version: number
  activePresetId: string
  presets: PresetGroup[]
}

export interface ShareCodeMetadata {
  sourceModel: MonitorModel
  sourceOsMajor: number
  unknownSourceModel: boolean
}

export interface PresetImportResult {
  ok: boolean
  error: string
  importedIds: string[]
  importedNames: string[]
  sourceModel: MonitorModel
  sourceOsMajor: number
  modelMismatch: boolean
  osMismatch: boolean
  unknownSourceModel: boolean
  droppedUnsupportedKeys: number
}

export const MODEL_OPTIONS: Array<{ value: MonitorModel; label: string }> = [
  { value: 'auto', label: '自动识别（推荐）' },
  { value: '27u_2025', label: 'Redmi G Pro 27U (2025)' },
  { value: '27u_2026', label: 'Redmi G Pro 27U (2026)' },
  { value: '32u_2026', label: 'Redmi G Pro 32U (2026)' },
]

export const SOURCE_ITEMS = [
  { id: 29, name: 'DP' },
  { id: 23, name: 'HDMI 1' },
  { id: 24, name: 'HDMI 2' },
  { id: 30, name: 'USB-C' },
] as const

export const SOUND_OUTPUT_ITEMS = [
  { value: 0, label: '扬声器' },
  { value: 8, label: 'HDMI eARC' },
  { value: 5, label: '耳机孔' },
] as const

export const LOCAL_DIMMING_ITEMS = [
  { value: 0, label: '关' },
  { value: 1, label: '低' },
  { value: 2, label: '中' },
  { value: 3, label: '高' },
] as const

export const COLOR_TEMP_ITEMS = [
  { value: 0, label: '冷' },
  { value: 1, label: '标准' },
  { value: 2, label: '暖' },
  { value: 8, label: '原色' },
  { value: 3, label: '自定义' },
] as const

export const RESPONSE_TIME_ITEMS = [
  { value: 1, label: '普通' },
  { value: 2, label: '快速' },
  { value: 3, label: '高速' },
] as const

export const HDR_TONE_ITEMS = [
  { value: 0, label: 'HGIG' },
  { value: 1, label: '层次' },
  { value: 2, label: '动态' },
  { value: 3, label: '明亮' },
] as const

export const GAMUT_ITEMS = [
  { value: 0, label: '自动' },
  { value: 3, label: 'sRGB' },
  { value: 6, label: 'DCI-P3' },
  { value: 4, label: 'AdobeRGB' },
  { value: 5, label: 'BT2020' },
  { value: 7, label: 'BT709' },
] as const

export const MEMC_ITEMS = [
  { value: 0, label: '关' },
  { value: 1, label: '低' },
  { value: 2, label: '中' },
  { value: 3, label: '高' },
] as const

export const CROSSHAIR_ITEMS = [
  { value: 0, label: '关' },
  { value: 1, label: '准星 1' },
  { value: 2, label: '准星 2' },
  { value: 3, label: '准星 3' },
  { value: 4, label: '准星 4' },
  { value: 5, label: '准星 5' },
] as const

export const SNIPER_SCOPE_ITEMS = [
  { value: 0, label: '关' },
  { value: 1, label: '1.1x' },
  { value: 3, label: '1.3x' },
  { value: 5, label: '1.5x' },
  { value: 7, label: '1.7x' },
  { value: 10, label: '2.0x' },
] as const

export const FPS_COUNTER_ITEMS = [
  { value: 0, label: '关' },
  { value: 1, label: '刷新率' },
  { value: 2, label: '柱状图' },
] as const

// Values in seconds — matches MonitorController.java
export const GAME_TIMER_ITEMS = [
  { value: 0, label: '关' },
  { value: 60, label: '1 分钟' },
  { value: 300, label: '5 分钟' },
  { value: 1800, label: '30 分钟' },
  { value: 3600, label: '60 分钟' },
] as const

export const BLACK_STRETCH_ITEMS = [
  { value: 0, label: '关闭' },
  { value: 1, label: '低' },
  { value: 2, label: '中' },
  { value: 3, label: '高' },
] as const

export const SCREEN_LIGHT_MODE_ITEMS = [
  { value: 0, label: '照明' },
  { value: 1, label: '氛围' },
  { value: 2, label: '纯色' },
  { value: 3, label: '七彩' },
  { value: 4, label: '关' },
] as const

export const SCREEN_LIGHT_TEMP_ITEMS = [
  { value: 2, label: '冷白' },
  { value: 1, label: '标准' },
  { value: 0, label: '暖光' },
] as const

export const SCREEN_LIGHT_COLOR_ITEMS = [
  { value: 0, label: '青' },
  { value: 1, label: '橙' },
  { value: 2, label: '绿' },
  { value: 3, label: '黄' },
  { value: 4, label: '红' },
] as const

export const BACK_LIGHT_MODE_ITEMS = [
  { value: 0, label: '关' },
  { value: 1, label: '常亮' },
  { value: 2, label: '呼吸' },
  { value: 3, label: '七彩梦境' },
  { value: 4, label: '七彩跑马灯' },
  { value: 5, label: '屏幕同色' },
] as const

export const BACK_LIGHT_SWATCHES = [
  { value: 0, color: '#1E64FF', name: '深蓝' },
  { value: 1, color: '#2096FF', name: '天蓝' },
  { value: 2, color: '#00E5D0', name: '青色' },
  { value: 3, color: '#14E050', name: '绿色' },
  { value: 4, color: '#FFF275', name: '浅黄' },
  { value: 5, color: '#FFE01B', name: '黄色' },
  { value: 6, color: '#FFA51F', name: '橙黄' },
  { value: 7, color: '#FF5A1F', name: '橙红' },
  { value: 8, color: '#FF2020', name: '红色' },
  { value: 9, color: '#FF2A85', name: '玫红' },
  { value: 10, color: '#D946EF', name: '粉紫' },
  { value: 11, color: '#8B3DFF', name: '紫色' },
] as const

export const HDR_PICTURE_MODES = new Set([
  4, 5, 6, 13, 15, 16, 17, 18, 19, 22,
  25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 55, 59, 61, 76,
])

export const GAME_PICTURE_MODES = new Set([
  10, 13, 16, 25, 26, 27, 28, 29, 64, 65, 66, 67, 68,
])

export function isHdrPictureMode(mode: number): boolean {
  return HDR_PICTURE_MODES.has(mode)
}

export function isGamePictureMode(mode: number): boolean {
  return GAME_PICTURE_MODES.has(mode)
}

export function isValidSource(id: number): boolean {
  return id === 23 || id === 24 || id === 29 || id === 30
}

export function capabilitiesFor(model: MonitorModel): MonitorCapabilities {
  if (model === '27u_2025') {
    return {
      hasUsbC: false,
      hasEarc: false,
      hasGameTimer: false,
      hasStopwatch: false,
      fpsBinaryOnly: true,
      hasBackRgbLight: true,
      hasDynamicDefinition: false,
      hasBlackStretch: false,
    }
  }
  return {
    hasUsbC: true,
    hasEarc: true,
    hasGameTimer: true,
    hasStopwatch: true,
    fpsBinaryOnly: false,
    hasBackRgbLight: false,
    hasDynamicDefinition: true,
    hasBlackStretch: true,
  }
}

export function defaultPictureSlotValues(model: MonitorModel, isHdr: boolean): Record<string, number> {
  const out: Record<string, number> = {
    picture_mode: isHdr ? 18 : 14,
    light_sensor: 0,
    backlight: isHdr ? 80 : 50,
    black_level: 50,
    contrast: 50,
    saturation: 50,
    hue: 50,
    sharpness: 0,
    color_temp: 1,
    local_dimming: isHdr ? 2 : 0,
    memc: 0,
    response_time: 2,
    gamut: 0,
  }
  if (isHdr) {
    out.hdr_tone_mapping = 0
  }
  if (model !== 'auto' && capabilitiesFor(model).hasDynamicDefinition) {
    out.dynamic_definition = 0
  }
  return out
}

export function defaultSharedValues(model: MonitorModel, options: PresetOptions): Record<string, number> {
  const out: Record<string, number> = {}
  if (options.displaySync) {
    out.freesync = 0
    out.mode_320 = 0
  }
  if (options.gameTools) {
    out.crosshair = 0
    out.dynamic_crosshair = 0
    out.sniper_scope = 0
    out.sniper_night = 0
    if (model !== 'auto') {
      const caps = capabilitiesFor(model)
      if (!caps.fpsBinaryOnly) out.fps_counter = 0
      if (caps.fpsBinaryOnly) out.fps_counter_legacy = 0
      if (caps.hasGameTimer) out.game_timer = 0
      if (caps.hasBlackStretch) out.black_stretch = 0
      if (caps.hasStopwatch) out.stopwatch = 0
    }
  }
  if (options.screenLight && model !== 'auto') {
    if (capabilitiesFor(model).hasBackRgbLight) {
      out.back_light_mode = 0
    } else {
      out.light_mode = 4
    }
  }
  if (options.audio) {
    out.sound_output = 0
    out.volume = 20
    out.muted = 0
  }
  if (options.inputSource) {
    out.source = 29
  }
  return out
}

export function modelDisplayName(model: MonitorModel): string {
  switch (model) {
    case '27u_2025': return 'Redmi G Pro 27U (2025)'
    case '27u_2026': return 'Redmi G Pro 27U (2026)'
    case '32u_2026': return 'Redmi G Pro 32U (2026)'
    default: return '自动识别'
  }
}

export function detectMonitorModel(
  reportedModelId = '',
  marketName = '',
  override: MonitorModel = 'auto',
): MonitorModel {
  if (override !== 'auto') return override
  const mn = marketName.toLowerCase()
  if (mn.includes('p32uea') || mn.includes('32u')) return '32u_2026'
  if (mn.includes('p27uea')) return '27u_2026'
  if (mn.includes('p27uda')) return '27u_2025'
  if (reportedModelId === '27u_2025' || reportedModelId === '27u_2026' || reportedModelId === '32u_2026') {
    return reportedModelId
  }
  if (mn.includes('27u')) {
    return mn.includes('2025') ? '27u_2025' : '27u_2026'
  }
  return 'auto'
}

export function parseOsMajorVersion(raw: string): number {
  const trimmed = raw.trim()
  if (trimmed.length < 3) return 0
  const lower = trimmed.toLowerCase()
  if (!lower.startsWith('os')) return 0
  const m = lower.slice(2).match(/^\d+/)
  if (!m) return 0
  const n = Number.parseInt(m[0], 10)
  return Number.isFinite(n) ? Math.min(Math.max(n, 0), 255) : 0
}

export function createDefaultMonitorState(): MonitorState {
  return {
    source: 29,
    volume: 30,
    volumeMax: 100,
    backlight: 50,
    muted: false,
    screenOff: false,
    isHdr: false,

    pictureMode: 14,
    pictureScenario: -1,
    lightSensor: 0,
    blackLevel: 50,
    contrast: 50,
    saturation: 50,
    hue: 50,
    sharpness: 50,
    colorTemp: 1,
    redGain: 1024,
    greenGain: 1024,
    blueGain: 1024,
    localDimming: 0,
    hdrToneMapping: 0,
    dynamicDefinition: 0,
    blackStretch: 0,
    memc: 0,
    responseTime: 2,
    gamut: 3,

    freesync: 0,
    mode320: 0,

    crosshair: 0,
    dynamicCrosshair: 0,
    sniperScope: 0,
    sniperNight: 0,
    fpsCounter: 0,
    fpsCounterLegacy: 0,
    stopwatch: 0,
    gameTimer: 0,

    lightMode: 4,
    lightBrightness: 9,
    lightTemp: 1,
    lightColor: 0,

    backLightMode: 0,
    backLightColor: 0,

    soundOutput: 0,

    productModel: '',
    deviceCode: '',
    marketName: '',
    modelId: '',
    osMajor: 0,
    fullStateLoaded: false,
  }
}

export function effectiveHdr(state: MonitorState): boolean {
  // Older companions report isHdr=false for custom (0) even in an HDR mode.
  const mode = state.pictureScenario > 0 ? state.pictureScenario : state.pictureMode
  return state.isHdr || isHdrPictureMode(mode)
}

export function primaryPictureMode(mode: number): 'standard' | 'game' | 'movie' | null {
  if (mode === 14 || mode === 18 || (mode >= 69 && mode <= 73) || (mode >= 30 && mode <= 34)) {
    return 'standard'
  }
  if (isGamePictureMode(mode)) return 'game'
  if (mode === 9 || mode === 17) return 'movie'
  return null
}

export function targetPictureModeFor(kind: 'standard' | 'game' | 'movie', isHdr: boolean): number {
  if (kind === 'game') return isHdr ? 16 : 10
  if (kind === 'movie') return isHdr ? 17 : 9
  return isHdr ? 18 : 14
}
