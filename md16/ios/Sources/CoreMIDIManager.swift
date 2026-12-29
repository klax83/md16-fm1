import Foundation
import CoreMIDI
import Combine

/// Native iOS CoreMIDI USB-C & BLE-MIDI SysEx Engine for M-VAVE FM-1 (MD-16 v3).
final class CoreMIDIManager: ObservableObject {
    @Published var statusText: String = "SCANNING USB-C / BLE MIDI..."
    @Published var isConnected: Bool = false

    var onSysexReceived: (([UInt8]) -> Void)?

    private var client: MIDIClientRef = 0
    private var inPort: MIDIPortRef = 0
    private var outPort: MIDIPortRef = 0
    private var destEndpoint: MIDIEndpointRef = 0
    private var connectedSources: Set<MIDIEndpointRef> = []
    private var sysexBuf: [UInt8] = []
    private var inSysex: Bool = false

    init() {
        setupMIDI()
    }

    deinit {
        for src in connectedSources {
            MIDIPortDisconnectSource(inPort, src)
        }
        if inPort != 0 { MIDIPortDispose(inPort) }
        if outPort != 0 { MIDIPortDispose(outPort) }
        if client != 0 { MIDIClientDispose(client) }
    }

    private func setupMIDI() {
        let status = MIDIClientCreateWithBlock("MD16Coach" as CFString, &client) { [weak self] _ in
            DispatchQueue.main.async { self?.refreshEndpoints() }
        }
        guard status == noErr else {
            statusText = "COREMIDI INIT ERR \(status)"
            return
        }

        MIDIInputPortCreateWithBlock(client, "MD16In" as CFString, &inPort) { [weak self] pktListPtr, _ in
            self?.handlePacketList(pktListPtr)
        }
        MIDIOutputPortCreate(client, "MD16Out" as CFString, &outPort)
        refreshEndpoints()
    }

    func refreshEndpoints() {
        // Connect all MIDI sources (USB-C FM-1 + BLE-MIDI), avoiding duplicate connections
        let srcCount = MIDIGetNumberOfSources()
        var currentSources: Set<MIDIEndpointRef> = []
        var foundName: String? = nil
        for i in 0..<srcCount {
            let src = MIDIGetSource(i)
            currentSources.insert(src)
            if !connectedSources.contains(src) {
                MIDIPortConnectSource(inPort, src, nil)
            }
            let name = endpointName(src)
            if foundName == nil || name.localizedCaseInsensitiveContains("FM1") || name.localizedCaseInsensitiveContains("FM-1") {
                foundName = name
            }
        }
        for stale in connectedSources.subtracting(currentSources) {
            MIDIPortDisconnectSource(inPort, stale)
        }
        connectedSources = currentSources

        // Pick best destination (prefer FM-1)
        let dstCount = MIDIGetNumberOfDestinations()
        destEndpoint = 0
        for i in 0..<dstCount {
            let dst = MIDIGetDestination(i)
            let name = endpointName(dst)
            if destEndpoint == 0 || name.localizedCaseInsensitiveContains("FM1") || name.localizedCaseInsensitiveContains("FM-1") {
                destEndpoint = dst
                foundName = name
            }
        }

        if destEndpoint != 0, let name = foundName {
            isConnected = true
            statusText = "USB/BLE: \(String(name.prefix(20)))"
        } else {
            isConnected = false
            statusText = "PLUG IN FM-1 (USB-C) OR TAP BLE"
        }
    }

    private func endpointName(_ ep: MIDIEndpointRef) -> String {
        var str: Unmanaged<CFString>?
        if MIDIObjectGetStringProperty(ep, kMIDIPropertyDisplayName, &str) == noErr, let s = str?.takeRetainedValue() {
            return s as String
        }
        if MIDIObjectGetStringProperty(ep, kMIDIPropertyName, &str) == noErr, let s = str?.takeRetainedValue() {
            return s as String
        }
        return "MIDI Device"
    }

    private func handlePacketList(_ listPtr: UnsafePointer<MIDIPacketList>) {
        // Use CoreMIDI's ARM64-safe unsafeSequence() (never copy MIDIPacket to stack before MIDIPacketNext!)
        for pktPtr in listPtr.unsafeSequence() {
            let count = Int(pktPtr.pointee.length)
            let dataPtr = UnsafeRawPointer(pktPtr).advanced(by: MemoryLayout<MIDIPacket>.offset(of: \.data)!)
            let bytes = dataPtr.assumingMemoryBound(to: UInt8.self)
            for i in 0..<count {
                let b = bytes[i]
                if b == 0xF0 {
                    sysexBuf = [0xF0]
                    inSysex = true
                } else if b == 0xF7 && inSysex {
                    sysexBuf.append(0xF7)
                    let frame = sysexBuf
                    sysexBuf.removeAll(keepingCapacity: true)
                    inSysex = false
                    DispatchQueue.main.async { [weak self] in
                        self?.onSysexReceived?(frame)
                    }
                } else if b >= 0x80 && b < 0xF8 {
                    // Non-realtime status byte aborts any incomplete SysEx frame
                    inSysex = false
                    sysexBuf.removeAll(keepingCapacity: true)
                } else if inSysex && b < 0x80 {
                    sysexBuf.append(b)
                }
            }
        }
    }

    func sendSysex(_ bytes: [UInt8]) {
        guard destEndpoint != 0, !bytes.isEmpty else { return }
        let buf = UnsafeMutablePointer<UInt8>.allocate(capacity: bytes.count)
        buf.initialize(from: bytes, count: bytes.count)

        let req = UnsafeMutablePointer<MIDISysexSendRequest>.allocate(capacity: 1)
        req.pointee = MIDISysexSendRequest(
            destination: destEndpoint,
            data: buf,
            bytesToSend: UInt32(bytes.count),
            complete: false,
            reserved: (0, 0, 0),
            completionProc: { reqPtr in
                reqPtr.pointee.data.deallocate()
                reqPtr.deallocate()
            },
            completionRefCon: nil
        )
        let err = MIDISendSysex(req)
        if err != noErr {
            buf.deallocate()
            req.deallocate()
        }
    }
}
