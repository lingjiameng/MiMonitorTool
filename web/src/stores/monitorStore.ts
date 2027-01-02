import { computed, reactive, ref } from 'vue'
import { createTransport, HttpError, type ApiReply } from '../api/transport.ts'
import {
  capabilitiesFor,
  createDefaultMonitorState,
  detectMonitorModel,
  effectiveHdr as computeEffectiveHdr,
  isValidSource,
  modelDisplayName,
  targetPictureModeFor,
  type MonitorModel,
  type MonitorState,
  type PresetGroup,
  type PresetImportResult,
  type PresetOptions,
} from '../types/monitor.ts'
import {
  captureSnapshotPreset,
  composePresetPayload,
  defaultPresets,
  encodeShareText,
  exportPresetsJson,
  importPresetsJsonInto,
  importShareCodesInto,
} from '../core/presetEngine.ts'

export type TabKey = 'quick' | 'picture' | 'game' | 'light' | 'settings'
export type ToastKind = 'info' | 'success' | 'warning' | 'error'

const TOKEN_STORAGE_KEY = 'gpro_token'
const MODEL_OVERRIDE_KEY = 'gpro_model_override'
const MODEL_CONFIRMED_KEY = 'gpro_model_confirmed'

const { transport, isMock } = createTransport()

export const authPhase = ref<'checking' | 'pairing' | 'login' | 'ready'>('checking')
export const authError = ref('')
export const activeTab = ref<TabKey>('quick')
export const remoteOpen = ref(false)
export const online = ref(false)
export const busy = ref(false)
export const isDemoMode = ref(isMock)
export const deviceName = ref('')
export const deviceVersion = ref('')

export const monitor = reactive<MonitorState>(createDefaultMonitorState())
export const presets = ref<PresetGroup[]>(defaultPresets())
export const activePresetId = ref('')
export const modelOverride = ref<MonitorModel>(readStoredModelOverride())
export const modelConfirmed = ref<boolean>(readStoredModelConfirmed())

export const toast = reactive<{ visible: boolean; message: string; kind: ToastKind }>({
  visible: false,
  message: '',
  kind: 'info',
})

let toastTimer: number | null = null
let pollTimer: number | null = null
let pollingInFlight = false
const debounceTimers = new Map<string, number>()
let initialWebHash = ''
let latestWebHash = ''
let dismissedWebHash = ''
let listenersBound = false
let lastVersionCheckAt = 0

export const webUpdateAvailable = ref(false)

export const autoDetectedModel = computed<MonitorModel>(() =>
  detectMonitorModel(monitor.modelId, monitor.marketName || deviceName.value, 'auto'),
)

export const effectiveModel = computed<MonitorModel>(() =>
  detectMonitorModel(monitor.modelId, monitor.marketName || deviceName.value, modelOverride.value),
)

export const capabilities = computed(() => capabilitiesFor(effectiveModel.value))

export const effectiveModelLabel = computed(() => {
  if (effectiveModel.value !== 'auto') return modelDisplayName(effectiveModel.value)
  return monitor.marketName || deviceName.value || 'Redmi 显示器'
})

export const needsModelConfirm = computed(
  () => authPhase.value === 'ready' && monitor.fullStateLoaded && !modelConfirmed.value,
)

export const isHdr = computed(() => computeEffectiveHdr(monitor))

function readStoredModelOverride(): MonitorModel {
  try {
    const v = window.localStorage.getItem(MODEL_OVERRIDE_KEY)
    if (v === '27u_2025' || v === '27u_2026' || v === '32u_2026' || v === 'auto') return v
  } catch {
    // ignore storage errors
  }
  return 'auto'
}

function readStoredModelConfirmed(): boolean {
  try {
    return window.localStorage.getItem(MODEL_CONFIRMED_KEY) === '1'
  } catch {
    return false
  }
}

function readStoredToken(): string {
  try {
    return window.localStorage.getItem(TOKEN_STORAGE_KEY) || ''
  } catch {
    return ''
  }
}

function writeStoredToken(token: string): void {
  try {
    if (token) window.localStorage.setItem(TOKEN_STORAGE_KEY, token)
    else window.localStorage.removeItem(TOKEN_STORAGE_KEY)
  } catch {
    // ignore storage errors
  }
}

export function setModelOverride(model: MonitorModel): void {
  modelOverride.value = model
  try {
    window.localStorage.setItem(MODEL_OVERRIDE_KEY, model)
  } catch {
    // ignore
  }
}

export function confirmModelSelection(model: MonitorModel): void {
  setModelOverride(model)
  modelConfirmed.value = true
  try {
    window.localStorage.setItem(MODEL_CONFIRMED_KEY, '1')
  } catch {
    // ignore
  }
}

export function showToast(message: string, kind: ToastKind = 'info', durationMs = 3200): void {
  toast.message = message
  toast.kind = kind
  toast.visible = true
  if (toastTimer !== null) window.clearTimeout(toastTimer)
  toastTimer = window.setTimeout(() => {
    toast.visible = false
    toastTimer = null
  }, durationMs)
}

function applyReplyToState(r: ApiReply): void {
  if (typeof r.source === 'number' && isValidSource(r.source)) monitor.source = r.source
  if (typeof r.volume === 'number') monitor.volume = r.volume
  if (typeof r.volumeMax === 'number' && r.volumeMax > 0) monitor.volumeMax = r.volumeMax
  if (typeof r.backlight === 'number' && r.backlight >= 1 && r.backlight <= 100) monitor.backlight = r.backlight
  if (typeof r.muted === 'boolean') monitor.muted = r.muted
  if (typeof r.screenOff === 'boolean') monitor.screenOff = r.screenOff
  if (typeof r.isHdr === 'boolean') monitor.isHdr = r.isHdr
  if (typeof r.pictureMode === 'number') monitor.pictureMode = r.pictureMode
  if (typeof r.pictureScenario === 'number') monitor.pictureScenario = r.pictureScenario
  if (typeof r.localDimming === 'number') monitor.localDimming = r.localDimming
  if (typeof r.lightSensor === 'number') monitor.lightSensor = r.lightSensor
  if (typeof r.blackLevel === 'number') monitor.blackLevel = r.blackLevel
  if (typeof r.contrast === 'number') monitor.contrast = r.contrast
  if (typeof r.saturation === 'number') monitor.saturation = r.saturation
  if (typeof r.hue === 'number') monitor.hue = r.hue
  if (typeof r.sharpness === 'number') monitor.sharpness = r.sharpness
  if (typeof r.colorTemp === 'number') monitor.colorTemp = r.colorTemp
  if (typeof r.redGain === 'number') monitor.redGain = r.redGain
  if (typeof r.greenGain === 'number') monitor.greenGain = r.greenGain
  if (typeof r.blueGain === 'number') monitor.blueGain = r.blueGain
  if (typeof r.hdrToneMapping === 'number') monitor.hdrToneMapping = r.hdrToneMapping
  if (typeof r.dynamicDefinition === 'number') monitor.dynamicDefinition = r.dynamicDefinition
  if (typeof r.blackStretch === 'number') monitor.blackStretch = r.blackStretch
  if (typeof r.memc === 'number') monitor.memc = r.memc
  if (typeof r.responseTime === 'number') monitor.responseTime = r.responseTime
  if (typeof r.gamut === 'number') monitor.gamut = r.gamut
  if (typeof r.freesync === 'number') monitor.freesync = r.freesync
  if (typeof r.mode320 === 'number') monitor.mode320 = r.mode320
  if (typeof r.crosshair === 'number') monitor.crosshair = r.crosshair
  if (typeof r.dynamicCrosshair === 'number') monitor.dynamicCrosshair = r.dynamicCrosshair
  if (typeof r.sniperScope === 'number') monitor.sniperScope = r.sniperScope
  if (typeof r.sniperNight === 'number') monitor.sniperNight = r.sniperNight
  if (typeof r.fpsCounter === 'number') monitor.fpsCounter = r.fpsCounter
  if (typeof r.fpsCounterLegacy === 'number') monitor.fpsCounterLegacy = r.fpsCounterLegacy
  if (typeof r.stopwatch === 'number') monitor.stopwatch = r.stopwatch
  if (typeof r.gameTimer === 'number') monitor.gameTimer = r.gameTimer
  if (typeof r.lightMode === 'number') monitor.lightMode = r.lightMode
  if (typeof r.lightBrightness === 'number') monitor.lightBrightness = r.lightBrightness
  if (typeof r.lightTemp === 'number') monitor.lightTemp = r.lightTemp
  if (typeof r.lightColor === 'number') monitor.lightColor = r.lightColor
  if (typeof r.backLightMode === 'number') monitor.backLightMode = r.backLightMode
  if (typeof r.backLightColor === 'number') monitor.backLightColor = r.backLightColor
  if (typeof r.soundOutput === 'number') monitor.soundOutput = r.soundOutput
  if (typeof r.productModel === 'string') monitor.productModel = r.productModel
  if (typeof r.deviceCode === 'string') monitor.deviceCode = r.deviceCode
  if (typeof r.marketName === 'string') monitor.marketName = r.marketName
  if (typeof r.modelId === 'string') monitor.modelId = r.modelId
  if (typeof r.osMajor === 'number' && r.osMajor > 0) monitor.osMajor = Math.min(r.osMajor, 255)
  if (r.cmd === 'FULLSTATE') monitor.fullStateLoaded = true
}

function handleAuthFailure(err: unknown): boolean {
  if (err instanceof HttpError && err.status === 401) {
    stopPolling()
    writeStoredToken('')
    transport.setToken('')
    online.value = false
    authError.value = '配对凭据已失效（可能已在显示器端重置 Token），请重新扫码或输入。'
    authPhase.value = 'login'
    return true
  }
  return false
}

function extractPairCodeFromHash(): string | null {
  const rawHash = window.location.hash
  if (!rawHash) return null
  const match = rawHash.match(/(?:^#|&)pair=([A-Za-z0-9_-]+)/)
  if (!match) return null
  // Immediately remove the one-time pairing code from the address bar / browser history
  window.history.replaceState(null, '', window.location.pathname + window.location.search)
  return match[1]
}

function bindLifecycleListeners(): void {
  if (listenersBound || typeof document === 'undefined') return
  listenersBound = true
  document.addEventListener('visibilitychange', () => {
    if (!document.hidden && authPhase.value === 'ready') {
      void checkForWebUpdate(false)
      void refreshState(false)
      void loadPresets()
    }
  })
  window.addEventListener('popstate', () => {
    if (remoteOpen.value) remoteOpen.value = false
  })
}

export function openRemote(): void {
  if (remoteOpen.value) return
  remoteOpen.value = true
  try {
    window.history.pushState({ gproRemote: true }, '')
  } catch {
    // ignore history errors in restricted frames
  }
}

export function closeRemote(): void {
  if (!remoteOpen.value) return
  try {
    if ((window.history.state as { gproRemote?: boolean } | null)?.gproRemote) {
      window.history.back()
      return
    }
  } catch {
    // ignore history errors
  }
  remoteOpen.value = false
}

export function applyWebUpdate(): void {
  stopPolling()
  window.location.reload()
}

export function dismissWebUpdate(): void {
  dismissedWebHash = latestWebHash
  webUpdateAvailable.value = false
}

async function checkForWebUpdate(force: boolean): Promise<void> {
  if (isMock) return
  const now = Date.now()
  if (!force && now - lastVersionCheckAt < 10_000) return
  lastVersionCheckAt = now
  try {
    const info = await transport.getInfo()
    if (!info.ok || !info.webHash) return
    if (info.version) deviceVersion.value = info.version
    if (!initialWebHash) {
      initialWebHash = info.webHash
      return
    }
    if (info.webHash !== initialWebHash) {
      latestWebHash = info.webHash
      if (dismissedWebHash !== info.webHash) {
        webUpdateAvailable.value = true
      }
    }
  } catch {
    // Ignore transient network failures during background version check
  }
}

export async function initStore(): Promise<void> {
  bindLifecycleListeners()
  authError.value = ''
  try {
    const info = await transport.getInfo()
    if (info.ok) {
      deviceName.value = info.modelName || ''
      deviceVersion.value = info.version || ''
      if (info.webHash) initialWebHash = info.webHash
    }
  } catch {
    // Allow fallback even if /api/info transiently fails
  }

  const pairCode = extractPairCodeFromHash()
  if (pairCode) {
    authPhase.value = 'pairing'
    try {
      const res = await transport.pair(pairCode)
      if (res.ok && res.token) {
        writeStoredToken(res.token)
        transport.setToken(res.token)
        await enterReadyState()
        showToast('扫码配对成功，已记住此设备。', 'success')
        return
      }
      authError.value =
        res.err === 'rate_limited'
          ? '尝试过于频繁，请稍后再试。'
          : '扫码配对码已过期或已被使用，请在显示器端刷新二维码或手动输入 Token。'
    } catch {
      authError.value = '连接显示器失败，请确认与显示器处于同一局域网。'
    }
    authPhase.value = 'login'
    return
  }

  if (isMock) {
    await enterReadyState()
    return
  }

  const saved = readStoredToken()
  if (!saved) {
    authPhase.value = 'login'
    return
  }

  try {
    const verify = await transport.verifyToken(saved)
    if (verify.ok) {
      transport.setToken(saved)
      await enterReadyState()
      return
    }
    if (verify.status === 401) {
      writeStoredToken('')
      authError.value = '已保存的 Token 已失效，请重新扫码或输入。'
    } else if (verify.status === 429) {
      authError.value = '尝试过于频繁，请稍后再试。'
    }
  } catch {
    authError.value = '无法连接到显示器，请检查网络或重新扫描二维码。'
  }
  authPhase.value = 'login'
}

export async function loginWithToken(rawToken: string): Promise<void> {
  const token = rawToken.trim().toUpperCase()
  if (!token) {
    authError.value = '请输入显示器上显示的配对 Token。'
    return
  }
  authError.value = ''
  busy.value = true
  try {
    const verify = await transport.verifyToken(token)
    if (verify.ok) {
      writeStoredToken(token)
      transport.setToken(token)
      await enterReadyState()
      showToast('连接成功！', 'success')
      return
    }
    authError.value =
      verify.status === 429
        ? '失败次数过多，请等待 15 秒后重试。'
        : 'Token 不正确，请核对显示器上的 10 位配对 Token。'
  } catch {
    authError.value = '连接显示器失败，请确认与显示器在同一局域网。'
  } finally {
    busy.value = false
  }
}

export function logout(): void {
  stopPolling()
  writeStoredToken('')
  transport.setToken('')
  online.value = false
  authError.value = ''
  authPhase.value = 'login'
}

async function enterReadyState(): Promise<void> {
  authPhase.value = 'ready'
  await Promise.all([refreshState(true), loadPresets()])
  startPolling()
}

export async function refreshState(full = false): Promise<void> {
  if (authPhase.value !== 'ready' || pollingInFlight) return
  pollingInFlight = true
  const wasOnline = online.value
  try {
    const reply = full ? await transport.getFullState() : await transport.getState()
    if (reply.ok) {
      applyReplyToState(reply)
      online.value = true
      if (full) {
        void loadPresets()
      }
      if (!wasOnline) {
        void checkForWebUpdate(true)
      }
    } else {
      online.value = false
    }
  } catch (err) {
    if (!handleAuthFailure(err)) {
      online.value = false
    }
  } finally {
    pollingInFlight = false
  }
}

function startPolling(): void {
  stopPolling()
  pollTimer = window.setInterval(() => {
    if (document.hidden || authPhase.value !== 'ready' || debounceTimers.size > 0) return
    void refreshState(false)
  }, 4_000)
}

function stopPolling(): void {
  if (pollTimer !== null) {
    window.clearInterval(pollTimer)
    pollTimer = null
  }
}

document.addEventListener('visibilitychange', () => {
  if (!document.hidden && authPhase.value === 'ready') {
    void refreshState(true)
  }
})

async function runCommand(line: string, quiet = false): Promise<boolean> {
  try {
    const reply = await transport.sendCommand(line)
    if (reply.ok) {
      applyReplyToState(reply)
      online.value = true
      return true
    }
    if (!quiet) showToast(`执行失败：${reply.err || '未知错误'}`, 'warning')
    return false
  } catch (err) {
    if (!handleAuthFailure(err)) {
      online.value = false
      if (!quiet) showToast('指令发送失败，请检查网络连接。', 'error')
    }
    return false
  }
}

function scheduleDebounced(key: string, fn: () => void, delayMs = 90): void {
  const existing = debounceTimers.get(key)
  if (existing !== undefined) window.clearTimeout(existing)
  const id = window.setTimeout(() => {
    debounceTimers.delete(key)
    fn()
  }, delayMs)
  debounceTimers.set(key, id)
}

export function setBacklight(val: number): void {
  const clamped = Math.min(Math.max(Math.round(val), 1), 100)
  monitor.backlight = clamped
  scheduleDebounced('backlight', () => {
    void runCommand(`BACKLIGHT ${clamped}`, true)
  })
}

export function setVolume(val: number): void {
  const clamped = Math.min(Math.max(Math.round(val), 0), 100)
  monitor.volume = clamped
  if (clamped > 0) monitor.muted = false
  scheduleDebounced('volume', () => {
    void runCommand(`VOLUME ${clamped}`, true)
  })
}

export async function toggleMute(): Promise<void> {
  const ok = await runCommand('MUTE')
  if (ok) showToast(monitor.muted ? '已静音' : '已取消静音', 'info', 1600)
}

export async function switchSource(sourceId: number): Promise<void> {
  const prev = monitor.source
  monitor.source = sourceId
  const ok = await runCommand(`SOURCE ${sourceId}`)
  if (!ok) monitor.source = prev
}

export async function setParam(key: string, value: number, debounce = false): Promise<void> {
  const intVal = Math.round(value)
  const stateMap: Record<string, keyof MonitorState> = {
    picture_mode: 'pictureMode',
    light_sensor: 'lightSensor',
    black_level: 'blackLevel',
    contrast: 'contrast',
    saturation: 'saturation',
    hue: 'hue',
    sharpness: 'sharpness',
    color_temp: 'colorTemp',
    local_dimming: 'localDimming',
    hdr_tone_mapping: 'hdrToneMapping',
    dynamic_definition: 'dynamicDefinition',
    black_stretch: 'blackStretch',
    memc: 'memc',
    response_time: 'responseTime',
    gamut: 'gamut',
    freesync: 'freesync',
    mode_320: 'mode320',
    crosshair: 'crosshair',
    dynamic_crosshair: 'dynamicCrosshair',
    sniper_scope: 'sniperScope',
    sniper_night: 'sniperNight',
    fps_counter: 'fpsCounter',
    fps_counter_legacy: 'fpsCounterLegacy',
    stopwatch: 'stopwatch',
    game_timer: 'gameTimer',
    sound_output: 'soundOutput',
  }
  const field = stateMap[key]
  if (field) {
    ;(monitor as unknown as Record<string, unknown>)[field] = intVal
  }
  const exec = () => {
    void runCommand(`SET ${key} ${intVal}`, debounce)
  }
  if (debounce) {
    scheduleDebounced(`param:${key}`, exec)
  } else {
    const ok = await runCommand(`SET ${key} ${intVal}`)
    if (ok && (key === 'freesync' || key === 'mode_320')) {
      window.setTimeout(() => void refreshState(true), 2500)
    }
  }
}

export async function setPictureModeKind(kind: 'standard' | 'game' | 'movie'): Promise<void> {
  const target = targetPictureModeFor(kind, isHdr.value)
  await setParam('picture_mode', target)
  window.setTimeout(() => void refreshState(true), 350)
}

export function setColorGains(r: number, g: number, b: number): void {
  const rc = Math.min(Math.max(Math.round(r), 524), 1524)
  const gc = Math.min(Math.max(Math.round(g), 524), 1524)
  const bc = Math.min(Math.max(Math.round(b), 524), 1524)
  monitor.colorTemp = 3
  monitor.redGain = rc
  monitor.greenGain = gc
  monitor.blueGain = bc
  scheduleDebounced('colorgains', () => {
    void runCommand(`COLORGAINS ${rc} ${gc} ${bc}`, true)
  }, 120)
}

export function setScreenLight(mode: number, brightness: number, temp: number, color: number, debounce = false): void {
  monitor.lightMode = mode
  monitor.lightBrightness = brightness
  monitor.lightTemp = temp
  monitor.lightColor = color
  const line = `LIGHT ${mode} ${brightness} ${temp} ${color}`
  if (debounce) scheduleDebounced('light', () => void runCommand(line, true), 100)
  else void runCommand(line)
}

export function setBackLight(mode: number, color: number): void {
  monitor.backLightMode = mode
  monitor.backLightColor = color
  void runCommand(`ATMOS ${mode} ${color}`)
}

export async function sendKey(keycode: string): Promise<void> {
  try {
    navigator.vibrate?.(12)
  } catch {
    // ignore
  }
  await runCommand(`KEY ${keycode}`, true)
}

export async function resetPictureMode(): Promise<void> {
  const ok = await runCommand('RESETPIC')
  if (ok) {
    showToast('已恢复当前画面模式默认值。', 'success')
    void refreshState(true)
  }
}

export async function loadPresets(): Promise<void> {
  try {
    const doc = await transport.getPresets()
    presets.value = doc.presets
    activePresetId.value = doc.activePresetId
  } catch (err) {
    handleAuthFailure(err)
  }
}

async function persistPresets(nextList: PresetGroup[], nextActiveId = activePresetId.value): Promise<boolean> {
  try {
    const res = await transport.savePresets({
      version: 2,
      activePresetId: nextActiveId,
      presets: nextList,
    })
    if (res.ok) {
      presets.value = nextList
      activePresetId.value = nextActiveId
      return true
    }
    showToast('保存预设到显示器失败。', 'error')
    return false
  } catch (err) {
    if (!handleAuthFailure(err)) {
      showToast('保存预设失败，请检查网络连接。', 'error')
    }
    return false
  }
}

async function fetchLatestPresetsForWrite(): Promise<{
  list: PresetGroup[]
  activeId: string
  syncedFromOther: boolean
} | null> {
  try {
    const prevSnapshot = JSON.stringify(presets.value)
    const doc = await transport.getPresets()
    const syncedFromOther = JSON.stringify(doc.presets) !== prevSnapshot
    presets.value = doc.presets
    activePresetId.value = doc.activePresetId
    return { list: doc.presets, activeId: doc.activePresetId, syncedFromOther }
  } catch (err) {
    if (!handleAuthFailure(err)) {
      showToast('无法同步显示器端最新预设，请检查网络连接。', 'error')
    }
    return null
  }
}

export async function applyPreset(id: string): Promise<void> {
  const latest = await fetchLatestPresetsForWrite()
  if (!latest) return
  const preset = latest.list.find((p) => p.id === id)
  if (!preset) {
    showToast('该预设已在其他设备被删除，已同步最新列表。', 'warning', 4000)
    return
  }
  const payload = composePresetPayload(preset, isHdr.value, effectiveModel.value)
  if (Object.keys(payload).length === 0) {
    showToast('该预设没有可应用的参数。', 'warning')
    return
  }
  busy.value = true
  try {
    const linkKeys = new Set(['source', 'mode_320', 'freesync'])
    const linkPayload: Record<string, number> = {}
    const remainingPayload: Record<string, number> = {}
    let willChangeLink = false
    for (const [k, v] of Object.entries(payload)) {
      if (linkKeys.has(k)) {
        linkPayload[k] = v
        const differs =
          !monitor.fullStateLoaded ||
          (k === 'source' && v !== monitor.source) ||
          (k === 'mode_320' && v !== monitor.mode320) ||
          (k === 'freesync' && v !== monitor.freesync)
        if (differs) willChangeLink = true
      } else {
        remainingPayload[k] = v
      }
    }

    let ok = false
    if (willChangeLink && Object.keys(remainingPayload).length > 0) {
      const linkOk = await runCommand(`PRESET ${JSON.stringify(linkPayload)}`)
      if (linkOk) {
        await new Promise((resolve) => window.setTimeout(resolve, 2200))
        ok = await runCommand(`PRESET ${JSON.stringify(remainingPayload)}`)
      }
    } else {
      ok = await runCommand(`PRESET ${JSON.stringify(payload)}`)
    }

    if (ok) {
      await persistPresets(latest.list, id)
      const suffix = latest.syncedFromOther ? '（已自动同步其他设备的最新预设）' : ''
      showToast(`已应用预设「${preset.name}」${suffix}`, 'success')
      void refreshState(true)
    }
  } finally {
    busy.value = false
  }
}

export async function captureNewPreset(name: string, options: PresetOptions): Promise<boolean> {
  const latest = await fetchLatestPresetsForWrite()
  if (!latest) return false
  const created = captureSnapshotPreset(latest.list, name, monitor, isHdr.value, options, effectiveModel.value)
  const ok = await persistPresets([...latest.list, created], created.id)
  if (ok) {
    const suffix = latest.syncedFromOther ? '（已自动同步其他设备的最新预设）' : ''
    showToast(`已保存新预设「${created.name}」${suffix}`, 'success')
  }
  return ok
}

export async function deletePreset(id: string): Promise<void> {
  const latest = await fetchLatestPresetsForWrite()
  if (!latest) return
  if (!latest.list.some((p) => p.id === id)) {
    showToast('该预设已在其他设备被删除，已同步最新列表。', 'info')
    return
  }
  const next = latest.list.filter((p) => p.id !== id)
  const nextActive = latest.activeId === id ? '' : latest.activeId
  const ok = await persistPresets(next, nextActive)
  if (ok) {
    const suffix = latest.syncedFromOther ? '（已自动同步其他设备的最新预设）' : ''
    showToast(`已删除预设${suffix}。`, 'info')
  }
}

export async function updatePresetOptions(id: string, options: PresetOptions): Promise<void> {
  const latest = await fetchLatestPresetsForWrite()
  if (!latest) return
  if (!latest.list.some((p) => p.id === id)) {
    showToast('该预设已在其他设备被删除，已同步最新列表。', 'warning', 4000)
    return
  }
  const next = latest.list.map((p) => (p.id === id ? { ...p, options: { ...options } } : p))
  const ok = await persistPresets(next, latest.activeId)
  if (ok && latest.syncedFromOther) {
    showToast('已自动同步其他设备的最新预设。', 'info')
  }
}

export function buildShareCode(id: string): string | null {
  const preset = presets.value.find((p) => p.id === id)
  if (!preset) return null
  return encodeShareText(preset, effectiveModel.value, monitor.osMajor)
}

export async function importShareCodes(text: string): Promise<PresetImportResult> {
  const latest = await fetchLatestPresetsForWrite()
  const baseList = latest ? latest.list : presets.value
  const baseActive = latest ? latest.activeId : activePresetId.value
  const { nextPresets, result } = importShareCodesInto(
    baseList,
    text,
    effectiveModel.value,
    monitor.osMajor,
  )
  if (!result.ok) {
    showToast(result.error, 'error', 4200)
    return result
  }
  const saved = await persistPresets(nextPresets, result.importedIds[0] || baseActive)
  if (saved) {
    const suffix = latest?.syncedFromOther ? '（已自动同步其他设备的最新预设）' : ''
    showToast(
      formatImportMessage(result) + suffix,
      result.modelMismatch || result.osMismatch || result.droppedUnsupportedKeys > 0 ? 'warning' : 'success',
      4800,
    )
  }
  return result
}

export function buildExportJson(): string {
  return exportPresetsJson(presets.value, effectiveModel.value, monitor.osMajor)
}

export async function importPresetsFromJson(text: string): Promise<PresetImportResult> {
  const latest = await fetchLatestPresetsForWrite()
  const baseList = latest ? latest.list : presets.value
  const baseActive = latest ? latest.activeId : activePresetId.value
  const { nextPresets, result } = importPresetsJsonInto(
    baseList,
    text,
    effectiveModel.value,
    monitor.osMajor,
  )
  if (!result.ok) {
    showToast(result.error, 'error', 4200)
    return result
  }
  const saved = await persistPresets(nextPresets, result.importedIds[0] || baseActive)
  if (saved) {
    const suffix = latest?.syncedFromOther ? '（已自动同步其他设备的最新预设）' : ''
    showToast(
      formatImportMessage(result) + suffix,
      result.modelMismatch || result.osMismatch || result.droppedUnsupportedKeys > 0 ? 'warning' : 'success',
      4800,
    )
  }
  return result
}

function formatImportMessage(res: PresetImportResult): string {
  let msg = `已导入 ${res.importedIds.length} 条预设`
  if (res.importedNames.length === 1) msg += `「${res.importedNames[0]}」`
  if (res.modelMismatch || res.osMismatch) {
    const modelLabel = res.unknownSourceModel
      ? '未知新款机型'
      : res.sourceModel !== 'auto'
        ? modelDisplayName(res.sourceModel)
        : ''
    const osLabel = res.sourceOsMajor > 0 ? `OS${res.sourceOsMajor}` : ''
    if (modelLabel && osLabel) msg += `（来源：${modelLabel} · ${osLabel}）`
    else if (modelLabel) msg += `（来源机型：${modelLabel}）`
    else if (osLabel) msg += `（来源系统：${osLabel}）`
  }
  if (res.droppedUnsupportedKeys > 0) {
    msg += `，已跳过 ${res.droppedUnsupportedKeys} 项不支持参数`
  }
  return msg + '。'
}
