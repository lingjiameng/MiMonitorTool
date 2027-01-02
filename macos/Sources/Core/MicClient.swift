import AudioToolbox
import CoreAudio
import Darwin
import Foundation

struct MicOutputDevice: Equatable, Identifiable {
    let uid: String
    let name: String
    let isVirtual: Bool
    var id: String { uid }
}

struct MicStatusInfo: Equatable {
    var text: String = "已关闭"
    var streaming: Bool = false
    var busy: Bool = false
    var retryPaused: Bool = false
}

struct MicCalibrationResult: Equatable {
    let ok: Bool
    let recommendedDb: Int
    let message: String
}

/// Pure-Swift DSP and framing helpers shared between MicClient and unit tests.
enum MicAudioDSP {
    static let frameTypeHeartbeat: UInt8 = 0x00
    static let frameTypePcm: UInt8 = 0x01
    static let frameTypePreempted: UInt8 = 0x02
    static let cmdPause: UInt8 = 0x10
    static let cmdResume: UInt8 = 0x11

    static let maxGainDb: Int = 48
    static let maxGainPercent: Int = 25119
    static let maxFrameBytes: Int = 65536

    static func gainPercentToDb(_ pct: Int) -> Int {
        let clamped = min(max(Double(pct), 100.0), Double(maxGainPercent))
        let db = Int((20.0 * log10(clamped / 100.0)).rounded())
        return min(max(db, 0), maxGainDb)
    }

    static func gainDbToPercent(_ db: Int) -> Int {
        let clampedDb = min(max(db, 0), maxGainDb)
        let pct = Int((100.0 * pow(10.0, Double(clampedDb) / 20.0)).rounded())
        return min(max(pct, 100), maxGainPercent)
    }

    /// Apply linear software gain + smooth tanh soft-limiter (caps output within +/-0.98 FS).
    @inline(__always)
    static func applyGainAndSoftLimit(_ sample: Int16, gain: Float) -> Int16 {
        let x = (Float(sample) / 32768.0) * gain
        let absX = abs(x)
        let knee: Float = 0.85
        let headroom: Float = 0.13
        let y: Float
        if absX > knee {
            let compressed = knee + headroom * tanhf((absX - knee) / headroom)
            y = x >= 0 ? compressed : -compressed
        } else {
            y = x
        }
        let clamped = min(max(y, -1.0), 1.0)
        return Int16(clamped * 32767.0)
    }

    static func applyGainBuffer(_ data: inout [UInt8], count: Int, gain: Float) {
        guard gain > 1.001, count >= 2 else { return }
        let sampleCount = count / 2
        data.withUnsafeMutableBytes { raw in
            guard let base = raw.baseAddress else { return }
            let samples = base.assumingMemoryBound(to: Int16.self)
            for i in 0..<sampleCount {
                let s = Int16(littleEndian: samples[i])
                samples[i] = applyGainAndSoftLimit(s, gain: gain).littleEndian
            }
        }
    }

    static func encodeControlFrame(type: UInt8) -> [UInt8] {
        [type, 0, 0, 0]
    }

    static func decodeFrameHeader(_ header: [UInt8]) -> (type: UInt8, length: Int)? {
        guard header.count >= 4 else { return nil }
        let type = header[0]
        let len = (Int(header[1]) << 16) | (Int(header[2]) << 8) | Int(header[3])
        return (type, len)
    }
}

// MARK: - CoreAudio Output Device Enumeration

enum MicDeviceDiscovery {
    private static let loopbackKeywords = [
        "blackhole", "vb-cable", "cable input", "loopback", "soundflower", "existential", "voicemeeter", "vac"
    ]
    private static let genericVirtualKeywords = [
        "virtual"
    ]

    static func isLoopbackVirtualName(_ name: String) -> Bool {
        let lower = name.lowercased()
        return loopbackKeywords.contains { lower.contains($0) }
    }

    static func isVirtualName(_ name: String) -> Bool {
        let lower = name.lowercased()
        if loopbackKeywords.contains(where: { lower.contains($0) }) { return true }
        return genericVirtualKeywords.contains { lower.contains($0) }
    }

    static func listOutputDevices() -> [MicOutputDevice] {
        var propAddr = AudioObjectPropertyAddress(
            mSelector: kAudioHardwarePropertyDevices,
            mScope: kAudioObjectPropertyScopeGlobal,
            mElement: kAudioObjectPropertyElementMain
        )
        var dataSize: UInt32 = 0
        guard AudioObjectGetPropertyDataSize(
            AudioObjectID(kAudioObjectSystemObject),
            &propAddr,
            0,
            nil,
            &dataSize
        ) == noErr, dataSize > 0 else {
            return []
        }

        let count = Int(dataSize) / MemoryLayout<AudioDeviceID>.size
        var deviceIds = [AudioDeviceID](repeating: 0, count: count)
        guard AudioObjectGetPropertyData(
            AudioObjectID(kAudioObjectSystemObject),
            &propAddr,
            0,
            nil,
            &dataSize,
            &deviceIds
        ) == noErr else {
            return []
        }

        var result: [MicOutputDevice] = []
        for devId in deviceIds {
            guard hasOutputChannels(devId),
                  let name = readStringProperty(devId, selector: kAudioObjectPropertyName),
                  let uid = readStringProperty(devId, selector: kAudioDevicePropertyDeviceUID),
                  !name.isEmpty, !uid.isEmpty else {
                continue
            }
            result.append(MicOutputDevice(uid: uid, name: name, isVirtual: isVirtualName(name)))
        }

        result.sort { a, b in
            let aLoop = isLoopbackVirtualName(a.name)
            let bLoop = isLoopbackVirtualName(b.name)
            if aLoop != bLoop { return aLoop }
            if a.isVirtual != b.isVirtual { return a.isVirtual }
            return a.name.localizedCaseInsensitiveCompare(b.name) == .orderedAscending
        }
        return result
    }

    static func matchVirtualCable(in devices: [MicOutputDevice], preferredName: String = "") -> MicOutputDevice? {
        let pref = preferredName.trimmingCharacters(in: .whitespacesAndNewlines)
        if !pref.isEmpty {
            if let exact = devices.first(where: { $0.name.caseInsensitiveCompare(pref) == .orderedSame }) {
                return exact
            }
            if let partial = devices.first(where: { $0.name.range(of: pref, options: .caseInsensitive) != nil }) {
                return partial
            }
            return nil
        }
        // Auto-match: prefer dedicated loopback virtual cables before generic virtual devices.
        if let loopback = devices.first(where: { isLoopbackVirtualName($0.name) }) {
            return loopback
        }
        return devices.first(where: { $0.isVirtual })
    }

    static func findVirtualCable(preferredName: String = "") -> MicOutputDevice? {
        matchVirtualCable(in: listOutputDevices(), preferredName: preferredName)
    }

    private static func hasOutputChannels(_ deviceId: AudioDeviceID) -> Bool {
        var propAddr = AudioObjectPropertyAddress(
            mSelector: kAudioDevicePropertyStreamConfiguration,
            mScope: kAudioDevicePropertyScopeOutput,
            mElement: kAudioObjectPropertyElementMain
        )
        var dataSize: UInt32 = 0
        guard AudioObjectGetPropertyDataSize(deviceId, &propAddr, 0, nil, &dataSize) == noErr,
              dataSize > 0 else {
            return false
        }
        let rawPtr = UnsafeMutableRawPointer.allocate(byteCount: Int(dataSize), alignment: MemoryLayout<AudioBufferList>.alignment)
        defer { rawPtr.deallocate() }
        guard AudioObjectGetPropertyData(deviceId, &propAddr, 0, nil, &dataSize, rawPtr) == noErr else {
            return false
        }
        let listPtr = rawPtr.bindMemory(to: AudioBufferList.self, capacity: 1)
        let buffers = UnsafeMutableAudioBufferListPointer(listPtr)
        return buffers.reduce(0) { $0 + Int($1.mNumberChannels) } > 0
    }

    private static func readStringProperty(_ deviceId: AudioDeviceID, selector: AudioObjectPropertySelector) -> String? {
        var propAddr = AudioObjectPropertyAddress(
            mSelector: selector,
            mScope: kAudioObjectPropertyScopeGlobal,
            mElement: kAudioObjectPropertyElementMain
        )
        var unmanaged: Unmanaged<CFString>?
        var dataSize = UInt32(MemoryLayout<Unmanaged<CFString>?>.size)
        let status = AudioObjectGetPropertyData(deviceId, &propAddr, 0, nil, &dataSize, &unmanaged)
        guard status == noErr, let cfStr = unmanaged?.takeRetainedValue() else { return nil }
        return cfStr as String
    }
}

// MARK: - AudioQueue Output Player

private final class AudioQueuePlayer {
    private static let bufferCount = 12
    private static let bufferCapacity = 16384

    private var queue: AudioQueueRef?
    private let lock = NSLock()
    private var freeBuffers: [AudioQueueBufferRef] = []
    private var closed = false

    func open(deviceUID: String, sampleRate: Int, channels: Int, bitsPerSample: Int) -> Bool {
        close()
        let bytesPerFrame = UInt32(channels * (bitsPerSample / 8))
        var asbd = AudioStreamBasicDescription(
            mSampleRate: Float64(sampleRate),
            mFormatID: kAudioFormatLinearPCM,
            mFormatFlags: kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked,
            mBytesPerPacket: bytesPerFrame,
            mFramesPerPacket: 1,
            mBytesPerFrame: bytesPerFrame,
            mChannelsPerFrame: UInt32(channels),
            mBitsPerChannel: UInt32(bitsPerSample),
            mReserved: 0
        )

        var newQueue: AudioQueueRef?
        let userData = Unmanaged.passUnretained(self).toOpaque()
        let callback: AudioQueueOutputCallback = { inUserData, _, inBuffer in
            guard let inUserData else { return }
            let player = Unmanaged<AudioQueuePlayer>.fromOpaque(inUserData).takeUnretainedValue()
            player.recycle(inBuffer)
        }

        let createStatus = AudioQueueNewOutput(&asbd, callback, userData, nil, nil, 0, &newQueue)
        guard createStatus == noErr, let q = newQueue else {
            return false
        }

        var cfUID: CFString = deviceUID as CFString
        let bindStatus = AudioQueueSetProperty(
            q,
            kAudioQueueProperty_CurrentDevice,
            &cfUID,
            UInt32(MemoryLayout<CFString>.size)
        )
        guard bindStatus == noErr else {
            AudioQueueDispose(q, true)
            return false
        }

        var allocated: [AudioQueueBufferRef] = []
        for _ in 0..<Self.bufferCount {
            var buf: AudioQueueBufferRef?
            guard AudioQueueAllocateBuffer(q, UInt32(Self.bufferCapacity), &buf) == noErr, let buf else {
                AudioQueueDispose(q, true)
                return false
            }
            allocated.append(buf)
        }

        lock.lock()
        closed = false
        freeBuffers = allocated
        lock.unlock()

        queue = q
        if AudioQueueStart(q, nil) != noErr {
            close()
            return false
        }
        return true
    }

    func write(_ bytes: [UInt8], count: Int) {
        guard count > 0, let q = queue else { return }
        var offset = 0
        while offset < count {
            let chunk = min(count - offset, Self.bufferCapacity)
            lock.lock()
            let maybeBuf = closed ? nil : freeBuffers.popLast()
            lock.unlock()
            guard let buf = maybeBuf else {
                // Queue is full; drop this chunk to keep latency bounded.
                return
            }
            bytes.withUnsafeBytes { raw in
                guard let src = raw.baseAddress else { return }
                memcpy(buf.pointee.mAudioData, src.advanced(by: offset), chunk)
            }
            buf.pointee.mAudioDataByteSize = UInt32(chunk)
            let err = AudioQueueEnqueueBuffer(q, buf, 0, nil)
            if err != noErr {
                recycle(buf)
                return
            }
            offset += chunk
        }
    }

    func flush() {
        guard let q = queue else { return }
        AudioQueueReset(q)
    }

    func close() {
        lock.lock()
        closed = true
        lock.unlock()
        if let q = queue {
            AudioQueueStop(q, true)
            AudioQueueDispose(q, true)
            queue = nil
        }
        lock.lock()
        freeBuffers.removeAll()
        lock.unlock()
    }

    private func recycle(_ buffer: AudioQueueBufferRef) {
        lock.lock()
        if !closed {
            freeBuffers.append(buffer)
        }
        lock.unlock()
    }

    deinit {
        close()
    }
}

// MARK: - Independent LAN Microphone Streaming Client

final class MicClient {
    var onStatus: ((MicStatusInfo) -> Void)?
    var onCalibration: ((MicCalibrationResult) -> Void)?

    private let cond = NSCondition()
    private let sendLock = NSLock()
    private var workerThread: Thread?

    private var running = false
    private var stopRequested = false
    private var forceNext = false
    private var retryNow = false
    private var pauseReconnect = false

    private var gain: Float = 16.0
    private var muted = false
    private var calibrating = false
    private var calibEnd: Date = .distantPast
    private var calibSumSq: Double = 0
    private var calibPeak: Double = 0
    private var calibSamples: UInt64 = 0

    private var hostPort: String = ""
    private var token: String = ""
    private var clientId: String = ""
    private var deviceName: String = "BlackHole 2ch"

    private var activeFd: Int32 = -1
    private var currentStatus = MicStatusInfo()

    deinit {
        stop()
    }

    func configure(
        enabled: Bool,
        hostPort: String,
        token: String,
        clientId: String,
        gain: Float,
        muted: Bool,
        deviceName: String = "BlackHole 2ch"
    ) {
        let clampedGain = min(max(gain, 1.0), 252.0)
        if !enabled {
            stop()
            setStatus("已关闭", streaming: false)
            return
        }

        cond.lock()
        let sameConnection = running
            && self.hostPort == hostPort
            && self.token == token
            && self.clientId == clientId
            && self.deviceName == deviceName
        self.gain = clampedGain
        let muteChanged = self.muted != muted
        self.muted = muted
        cond.unlock()

        if sameConnection {
            if muteChanged {
                sendControlFrame(muted ? MicAudioDSP.cmdPause : MicAudioDSP.cmdResume)
                if muted {
                    setStatus("已静音（电视端已停录）", streaming: false)
                }
            }
            return
        }

        stopWorker()

        cond.lock()
        self.hostPort = hostPort
        self.token = token
        self.clientId = clientId
        self.deviceName = deviceName.trimmingCharacters(in: .whitespacesAndNewlines)
        self.gain = clampedGain
        self.muted = muted
        self.stopRequested = false
        self.forceNext = false
        self.retryNow = false
        self.pauseReconnect = false
        self.running = true
        let hp = self.hostPort
        let tk = self.token
        let cid = self.clientId
        let dev = self.deviceName
        cond.unlock()

        let thread = Thread { [weak self] in
            self?.runLoop(hostPort: hp, token: tk, clientId: cid, deviceName: dev)
        }
        thread.name = "GProControl.MicClient"
        thread.qualityOfService = .userInteractive
        cond.lock()
        self.workerThread = thread
        cond.unlock()
        thread.start()
    }

    func setGain(_ newGain: Float) {
        cond.lock()
        gain = min(max(newGain, 1.0), 252.0)
        cond.unlock()
    }

    func setMuted(_ newMuted: Bool) {
        cond.lock()
        let prev = muted
        muted = newMuted
        let isRunning = running
        cond.unlock()
        if prev != newMuted && isRunning {
            sendControlFrame(newMuted ? MicAudioDSP.cmdPause : MicAudioDSP.cmdResume)
            if newMuted {
                setStatus("已静音（电视端已停录）", streaming: false)
            }
        }
    }

    func forceTakeover() {
        cond.lock()
        guard running else {
            cond.unlock()
            return
        }
        forceNext = true
        pauseReconnect = false
        cond.broadcast()
        cond.unlock()
        closeActiveSocket()
    }

    func retry() {
        cond.lock()
        guard running else {
            cond.unlock()
            return
        }
        retryNow = true
        pauseReconnect = false
        cond.broadcast()
        cond.unlock()
        closeActiveSocket()
    }

    func startCalibration() {
        cond.lock()
        guard running else {
            cond.unlock()
            return
        }
        let wasMuted = muted
        muted = false
        calibSumSq = 0
        calibPeak = 0
        calibSamples = 0
        calibEnd = Date().addingTimeInterval(3.0)
        calibrating = true
        cond.unlock()
        if wasMuted {
            sendControlFrame(MicAudioDSP.cmdResume)
        }
    }

    func stop() {
        stopWorker()
        setStatus("已关闭", streaming: false)
    }

    // MARK: - Worker Loop

    private func stopWorker() {
        cond.lock()
        stopRequested = true
        pauseReconnect = false
        retryNow = false
        forceNext = false
        calibrating = false
        let thread = workerThread
        cond.broadcast()
        cond.unlock()

        closeActiveSocket()

        if let thread {
            let deadline = Date().addingTimeInterval(2.5)
            while !thread.isFinished && Date() < deadline {
                Thread.sleep(forTimeInterval: 0.02)
            }
        }

        cond.lock()
        workerThread = nil
        running = false
        stopRequested = false
        cond.unlock()
    }

    private func setStatus(_ text: String, streaming: Bool, busy: Bool = false, retryPaused: Bool = false) {
        let next = MicStatusInfo(text: text, streaming: streaming, busy: busy, retryPaused: retryPaused)
        cond.lock()
        if currentStatus == next {
            cond.unlock()
            return
        }
        currentStatus = next
        cond.unlock()
        onStatus?(next)
    }

    private func closeActiveSocket() {
        cond.lock()
        let fd = activeFd
        activeFd = -1
        cond.unlock()
        if fd >= 0 {
            Darwin.shutdown(fd, SHUT_RDWR)
            Darwin.close(fd)
        }
    }

    private func sendControlFrame(_ cmd: UInt8) {
        cond.lock()
        let fd = activeFd
        cond.unlock()
        guard fd >= 0 else { return }
        let frame = MicAudioDSP.encodeControlFrame(type: cmd)
        sendLock.lock()
        _ = sendAll(fd: fd, data: frame)
        sendLock.unlock()
    }

    private func sleepInterruptible(ms: Int) {
        let deadline = Date().addingTimeInterval(Double(ms) / 1000.0)
        cond.lock()
        while !stopRequested && !forceNext && !retryNow && Date() < deadline {
            cond.wait(until: deadline)
        }
        cond.unlock()
    }

    private func waitWhilePausedReconnect() {
        cond.lock()
        while !stopRequested && pauseReconnect && !forceNext && !retryNow {
            cond.wait()
        }
        cond.unlock()
    }

    private func isStopped() -> Bool {
        cond.lock()
        let v = stopRequested
        cond.unlock()
        return v
    }

    private func runLoop(hostPort: String, token: String, clientId: String, deviceName: String) {
        guard let (host, port) = parseHostPort(hostPort) else {
            setStatus("未配置有效的显示器局域网地址", streaming: false, busy: false, retryPaused: true)
            return
        }
        let cid = clientId.isEmpty ? "mac" : clientId
        let hostName = localHostName()

        // Backoff schedule totaling 180s (3 min) before pausing auto-reconnect.
        let retryDelaysMs = [3000, 5000, 10000, 15000, 20000, 30000, 30000, 30000, 37000]
        var showConnecting = true
        var failCount = 0

        func backoffOrPause(_ baseReason: String) {
            cond.lock()
            let skip = stopRequested || pauseReconnect || forceNext || retryNow
            cond.unlock()
            if skip { return }

            if failCount < retryDelaysMs.count {
                if !baseReason.isEmpty {
                    setStatus(baseReason + "（自动重试中）", streaming: false, busy: false, retryPaused: false)
                }
                let delay = retryDelaysMs[failCount]
                failCount += 1
                sleepInterruptible(ms: delay)
            } else {
                var reason = baseReason
                cond.lock()
                if reason.isEmpty { reason = currentStatus.text }
                pauseReconnect = true
                cond.unlock()
                setStatus(reason + "（已暂停自动重试）", streaming: false, busy: false, retryPaused: true)
            }
        }

        while !isStopped() {
            cond.lock()
            let shouldWait = pauseReconnect && !forceNext && !retryNow
            cond.unlock()
            if shouldWait {
                waitWhilePausedReconnect()
                if isStopped() { break }
            }

            cond.lock()
            let manualWake = retryNow || forceNext
            retryNow = false
            if manualWake {
                failCount = 0
                showConnecting = true
                pauseReconnect = false
            }
            cond.unlock()

            guard let cable = MicDeviceDiscovery.findVirtualCable(preferredName: deviceName) else {
                showConnecting = true
                backoffOrPause("未检测到虚拟声卡（请安装任意虚拟声卡驱动，如 BlackHole 2ch）")
                continue
            }

            if showConnecting {
                setStatus("正在连接显示器麦克风...", streaming: false)
                showConnecting = false
            }

            let fd = connectWithTimeout(host: host, port: port, timeoutMs: 3000)
            if fd < 0 {
                if !isStopped() {
                    backoffOrPause("无法连接显示器 \(hostPort)")
                }
                continue
            }

            cond.lock()
            if stopRequested {
                cond.unlock()
                Darwin.close(fd)
                break
            }
            activeFd = fd
            let doForce = forceNext
            forceNext = false
            pauseReconnect = false
            cond.unlock()

            var hadSession = false
            var retryReason = ""
            let retryPauseMs = pumpSession(
                fd: fd,
                token: token,
                clientId: cid,
                hostName: hostName,
                force: doForce,
                cable: cable,
                hadSession: &hadSession,
                retryReason: &retryReason
            )
            if hadSession {
                failCount = 0
                showConnecting = true
            }
            closeActiveSocket()

            cond.lock()
            let paused = pauseReconnect
            let stopped = stopRequested
            cond.unlock()
            if !stopped && retryPauseMs > 0 && !paused {
                backoffOrPause(retryReason)
            }
        }
    }

    private func pumpSession(
        fd: Int32,
        token: String,
        clientId: String,
        hostName: String,
        force: Bool,
        cable: MicOutputDevice,
        hadSession: inout Bool,
        retryReason: inout String
    ) -> Int {
        var req = "MIC_STREAM \(token) \(clientId) \(hostName)"
        if force { req += " FORCE" }
        req += "\n"

        sendLock.lock()
        let sent = sendAll(fd: fd, data: Array(req.utf8))
        sendLock.unlock()
        if !sent {
            retryReason = "握手发送失败"
            return 2000
        }

        var tag = [UInt8](repeating: 0, count: 4)
        guard recvExact(fd: fd, buffer: &tag, count: 4) else {
            retryReason = "显示器未响应麦克风握手"
            return 2500
        }

        if tag != [0x47, 0x50, 0x4D, 0x43] { // "GPMC"
            let prefix = String(bytes: tag, encoding: .utf8) ?? ""
            let errLine = readRestOfLine(fd: fd, prefix: prefix)
            if errLine.contains("GPMIC_DISABLED") {
                retryReason = "显示器伴侣 App 未开启「麦克风推流」开关"
                return 3000
            }
            if errLine.contains("GPMIC_UNAUTHORIZED") {
                cond.lock(); pauseReconnect = true; cond.unlock()
                setStatus("Token 校验失败，请检查配对 Token 是否一致", streaming: false, busy: false, retryPaused: true)
                return 0
            }
            if errLine.contains("GPMIC_RATE_LIMITED") {
                cond.lock(); pauseReconnect = true; cond.unlock()
                setStatus("鉴权失败次数过多，请稍后手动重试", streaming: false, busy: false, retryPaused: true)
                return 0
            }
            if errLine.contains("GPMIC_UNAVAILABLE") {
                retryReason = "显示器录音权限未授予或麦克风不可用"
                return 4000
            }
            if errLine.hasPrefix("GPMIC_BUSY") {
                let owner = errLine.count > 11 ? String(errLine.dropFirst(11)) : ""
                let displayOwner = owner.isEmpty ? "其他设备" : owner
                cond.lock(); pauseReconnect = true; cond.unlock()
                setStatus("麦克风正被「\(displayOwner)」占用", streaming: false, busy: true, retryPaused: false)
                return 0
            }
            cond.lock(); pauseReconnect = true; cond.unlock()
            setStatus("显示器不支持新版麦克风协议（请升级伴侣 App）", streaming: false, busy: false, retryPaused: true)
            return 0
        }

        var fmt = [UInt8](repeating: 0, count: 6)
        guard recvExact(fd: fd, buffer: &fmt, count: 6) else {
            retryReason = "音频格式头读取失败"
            return 2000
        }

        let rate = (Int(fmt[0]) << 24) | (Int(fmt[1]) << 16) | (Int(fmt[2]) << 8) | Int(fmt[3])
        let channels = Int(fmt[4])
        let bits = Int(fmt[5])
        guard rate >= 8000, rate <= 384000, channels >= 1, channels <= 8, bits == 16 else {
            retryReason = "显示器返回的音频格式不受支持"
            return 4000
        }

        let player = AudioQueuePlayer()
        guard player.open(deviceUID: cable.uid, sampleRate: rate, channels: channels, bitsPerSample: bits) else {
            retryReason = "无法打开虚拟声卡输出：\(cable.name)"
            return 4000
        }
        defer { player.close() }
        hadSession = true

        cond.lock()
        var lastSentMuted = muted
        cond.unlock()
        if lastSentMuted {
            sendControlFrame(MicAudioDSP.cmdPause)
            setStatus("已静音（电视端已停录）", streaming: false)
        } else {
            setStatus("已连接（\(rate / 1000)kHz → \(cable.name)）", streaming: true)
        }

        var header = [UInt8](repeating: 0, count: 4)
        var payload = [UInt8](repeating: 0, count: 16384)

        while !isStopped() {
            cond.lock()
            let curMuted = muted
            let curGain = gain
            let isCalib = calibrating
            cond.unlock()

            if curMuted != lastSentMuted {
                lastSentMuted = curMuted
                if curMuted {
                    player.flush()
                    sendControlFrame(MicAudioDSP.cmdPause)
                    setStatus("已静音（电视端已停录）", streaming: false)
                } else {
                    sendControlFrame(MicAudioDSP.cmdResume)
                    setStatus("已连接（\(rate / 1000)kHz → \(cable.name)）", streaming: true)
                }
            }

            guard recvExact(fd: fd, buffer: &header, count: 4),
                  let (frameType, frameLen) = MicAudioDSP.decodeFrameHeader(header) else {
                break
            }
            if frameLen > MicAudioDSP.maxFrameBytes {
                break
            }
            if frameLen > payload.count {
                payload = [UInt8](repeating: 0, count: frameLen)
            }
            if frameLen > 0 && !recvExact(fd: fd, buffer: &payload, count: frameLen) {
                break
            }

            if frameType == MicAudioDSP.frameTypeHeartbeat {
                continue
            }
            if frameType == MicAudioDSP.frameTypePreempted {
                let by = frameLen > 0 ? (String(bytes: payload[0..<frameLen], encoding: .utf8) ?? "") : ""
                let owner = by.isEmpty ? "其他设备" : by
                player.flush()
                cond.lock(); pauseReconnect = true; cond.unlock()
                setStatus("已被「\(owner)」接管", streaming: false, busy: true, retryPaused: false)
                return 0
            }
            if frameType != MicAudioDSP.frameTypePcm || frameLen < 2 {
                continue
            }

            // 3-second local gain calibration on raw PCM before gain
            if isCalib {
                let sampleCount = frameLen / 2
                var batchSumSq: Double = 0
                var batchPeak: Double = 0
                payload.withUnsafeBytes { raw in
                    guard let base = raw.baseAddress else { return }
                    let samples = base.assumingMemoryBound(to: Int16.self)
                    for i in 0..<sampleCount {
                        let v = Double(Int16(littleEndian: samples[i])) / 32768.0
                        batchSumSq += v * v
                        let av = abs(v)
                        if av > batchPeak { batchPeak = av }
                    }
                }

                var finishedResult: MicCalibrationResult?
                cond.lock()
                calibSumSq += batchSumSq
                if batchPeak > calibPeak { calibPeak = batchPeak }
                calibSamples += UInt64(sampleCount)
                if Date() >= calibEnd {
                    calibrating = false
                    if calibSamples < 8000 || calibPeak < 0.001 {
                        finishedResult = MicCalibrationResult(
                            ok: false,
                            recommendedDb: 24,
                            message: "未检测到明显人声，请靠近显示器正常说话后重试"
                        )
                    } else {
                        let rms = sqrt(calibSumSq / Double(calibSamples))
                        let targetRms = 0.18
                        let peakHeadroom = 0.72
                        var recGain = targetRms / max(rms, 1e-4)
                        if calibPeak * recGain > peakHeadroom {
                            recGain = peakHeadroom / max(calibPeak, 1e-4)
                        }
                        let recDb = min(max(Int((20.0 * log10(max(recGain, 1.0))).rounded()), 0), MicAudioDSP.maxGainDb)
                        finishedResult = MicCalibrationResult(
                            ok: true,
                            recommendedDb: recDb,
                            message: "校准完成：已自动应用推荐增益 +\(recDb) dB"
                        )
                    }
                }
                cond.unlock()
                if let res = finishedResult {
                    onCalibration?(res)
                }
            }

            if curMuted {
                continue
            }

            MicAudioDSP.applyGainBuffer(&payload, count: frameLen, gain: curGain)
            player.write(payload, count: frameLen)
        }

        if !isStopped() {
            retryReason = "麦克风连接中断"
        }
        return 1500
    }

    // MARK: - POSIX Socket Helpers

    private func parseHostPort(_ raw: String) -> (String, UInt16)? {
        let trimmed = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return nil }
        let parts = trimmed.split(separator: ":", maxSplits: 1)
        let host = String(parts[0])
        let port: UInt16
        if parts.count == 2, let p = UInt16(parts[1]), p > 0 {
            port = p
        } else {
            port = 27892
        }
        return (host, port)
    }

    private func localHostName() -> String {
        let raw = Host.current().localizedName ?? ProcessInfo.processInfo.hostName
        let sanitized = raw.map { ch -> Character in
            ch.isWhitespace ? "_" : ch
        }
        let s = String(sanitized)
        return s.isEmpty ? "Mac" : String(s.prefix(40))
    }

    private func connectWithTimeout(host: String, port: UInt16, timeoutMs: Int) -> Int32 {
        var addr = sockaddr_in()
        addr.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
        addr.sin_family = sa_family_t(AF_INET)
        addr.sin_port = port.bigEndian
        guard host.withCString({ inet_pton(AF_INET, $0, &addr.sin_addr) }) == 1 else {
            return -1
        }

        let fd = Darwin.socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)
        guard fd >= 0 else { return -1 }

        var noSigPipe: Int32 = 1
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &noSigPipe, socklen_t(MemoryLayout<Int32>.size))

        let origFlags = fcntl(fd, F_GETFL, 0)
        _ = fcntl(fd, F_SETFL, origFlags | O_NONBLOCK)

        let rc = withUnsafePointer(to: &addr) { ptr in
            ptr.withMemoryRebound(to: sockaddr.self, capacity: 1) { sa in
                Darwin.connect(fd, sa, socklen_t(MemoryLayout<sockaddr_in>.size))
            }
        }

        if rc != 0 {
            if errno != EINPROGRESS {
                Darwin.close(fd)
                return -1
            }
            var elapsed = 0
            while elapsed < timeoutMs {
                if isStopped() {
                    Darwin.close(fd)
                    return -1
                }
                var pfd = pollfd(fd: fd, events: Int16(POLLOUT), revents: 0)
                let prc = Darwin.poll(&pfd, 1, 200)
                if prc > 0 {
                    var soErr: Int32 = 0
                    var len = socklen_t(MemoryLayout<Int32>.size)
                    getsockopt(fd, SOL_SOCKET, SO_ERROR, &soErr, &len)
                    if soErr != 0 {
                        Darwin.close(fd)
                        return -1
                    }
                    break
                } else if prc < 0 && errno != EINTR {
                    Darwin.close(fd)
                    return -1
                }
                elapsed += 200
            }
            if elapsed >= timeoutMs {
                Darwin.close(fd)
                return -1
            }
        }

        _ = fcntl(fd, F_SETFL, origFlags)
        var rcvTv = timeval(tv_sec: 6, tv_usec: 0)
        var sndTv = timeval(tv_sec: 3, tv_usec: 0)
        var nodelay: Int32 = 1
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &rcvTv, socklen_t(MemoryLayout<timeval>.size))
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &sndTv, socklen_t(MemoryLayout<timeval>.size))
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, socklen_t(MemoryLayout<Int32>.size))
        return fd
    }

    private func sendAll(fd: Int32, data: [UInt8]) -> Bool {
        var sent = 0
        return data.withUnsafeBytes { raw in
            guard let base = raw.baseAddress else { return false }
            while sent < data.count {
                let n = Darwin.send(fd, base.advanced(by: sent), data.count - sent, 0)
                if n <= 0 {
                    if n < 0 && errno == EINTR { continue }
                    return false
                }
                sent += n
            }
            return true
        }
    }

    private func recvExact(fd: Int32, buffer: inout [UInt8], count: Int) -> Bool {
        var got = 0
        return buffer.withUnsafeMutableBytes { raw in
            guard let base = raw.baseAddress else { return false }
            while got < count {
                let n = Darwin.recv(fd, base.advanced(by: got), count - got, 0)
                if n <= 0 {
                    if n < 0 && errno == EINTR { continue }
                    return false
                }
                got += n
            }
            return true
        }
    }

    private func readRestOfLine(fd: Int32, prefix: String) -> String {
        var out = prefix
        var ch: UInt8 = 0
        while out.count < 160 {
            let n = Darwin.recv(fd, &ch, 1, 0)
            if n <= 0 { break }
            if ch == 0x0A { break }
            if ch != 0x0D { out.append(Character(UnicodeScalar(ch))) }
        }
        return out
    }
}
