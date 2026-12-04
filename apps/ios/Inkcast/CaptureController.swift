import CoreImage
import Foundation
import InkcastCore

struct CaptureState {
    var capturing = false
    var intervalSeconds = 1
    var quad = PageQuad.standard
    /// Width over height of the upright camera image; 3:4 until the first frame says otherwise.
    var imageAspect = 3.0 / 4.0
    var session: String?
    var frames: [URL] = []
    /// The server's address as typed; empty to only save frames.
    var server = ""
    var connection = Connection.off
    var framesSent = 0
    var status = "Drag the corners onto the page, or find it, then start."
}

/// Looks at the page every `lookSeconds` while capturing: flattens it, lets the `StabilityGate` decide whether new ink
/// has settled, and saves the pages it lets through, sending them to the server too when one is set. `intervalSeconds`
/// is the shortest time between two pages. `state` lives on the main thread; ticks run on the camera's queue and keep their
/// own copy of the settings, so the two threads share nothing but the messages between them.
final class CaptureController: ObservableObject {
    @Published private(set) var state = CaptureState()
    let camera = CameraSession()
    private let uploader = FrameUploader()

    private let images = PageImages()
    private let hands = HandDetector()
    private let pages = PageDetector()
    private var gate = StabilityGate()

    // Only touched on the camera's queue.
    private var tickQuad = PageQuad.standard
    private var tickCapturing = false
    private var findPageRequested = false
    private var store: FrameStore?
    private var nextLookAt: TimeInterval = 0
    private var lastAspect = 0.0

    private static let serverKey = "server"
    /// Often enough to send soon after the pen lifts, seldom enough to leave the camera's queue mostly idle.
    private static let lookSeconds = 0.25

    init() {
        state.server = UserDefaults.standard.string(forKey: Self.serverKey) ?? ""
        uploader.onChange = { [weak self] connection, sent in
            self?.state.connection = connection
            self?.state.framesSent = sent
        }
        // The server on the other end may have an empty board, so the page goes again even if it hasn't changed.
        uploader.onOpen = { [weak self] in
            guard let self else { return }
            self.camera.queue.async { self.gate.forgetSent() }
        }
    }

    func startCamera() {
        camera.onFrame = { [weak self] frame in self?.onFrame(frame) }
        do {
            try camera.start()
        } catch {
            state.status = error.localizedDescription
        }
    }

    func moveCorner(_ index: Int, to corner: Corner) {
        setQuad(state.quad.moved(index, to: corner))
    }

    func setInterval(_ seconds: Int) {
        state.intervalSeconds = seconds
        camera.queue.async { self.gate.minGapSeconds = Double(seconds) }
    }

    /// Puts the corners on the page Vision finds in the next frame.
    func findPage() {
        state.status = "Looking for the page."
        camera.queue.async { self.findPageRequested = true }
    }

    /// Only while paused; the address is kept for the next launch.
    func setServer(_ text: String) {
        state.server = text
        UserDefaults.standard.set(text, forKey: Self.serverKey)
    }

    func start() {
        if !state.server.allSatisfy(\.isWhitespace) {
            guard let address = ServerAddress(state.server) else {
                state.status = "That isn't a server address; type one such as 192.168.0.97:8686."
                return
            }
            uploader.start(address)
        }
        camera.lock()
        state.capturing = true
        state.status = "Watching the page."
        camera.queue.async {
            if self.store == nil {
                do {
                    let store = try FrameStore(session: Self.sessionName())
                    self.store = store
                    DispatchQueue.main.async { self.state.session = store.session }
                } catch {
                    return self.publish("Couldn't make the session folder: \(error.localizedDescription)")
                }
            }
            self.gate.restart()
            self.nextLookAt = 0
            self.tickCapturing = true
        }
    }

    func pause() {
        state.capturing = false
        state.status = "Paused."
        camera.unlock()
        uploader.stop()
        camera.queue.async { self.tickCapturing = false }
    }

    /// Ends the session; the next start begins a new folder of frames. Only while paused.
    func newSession() {
        state.session = nil
        state.frames = []
        state.status = "Drag the corners onto the page, or find it, then start."
        camera.queue.async {
            self.store = nil
            self.gate.restart()
            self.gate.forgetSent()
        }
    }

    private func setQuad(_ quad: PageQuad) {
        state.quad = quad
        camera.queue.async { self.tickQuad = quad }
    }

    /// Called on the camera's queue for every frame; does nothing more unless a look is due.
    private func onFrame(_ frame: CVPixelBuffer) {
        let aspect = Double(CVPixelBufferGetWidth(frame)) / Double(CVPixelBufferGetHeight(frame))
        if aspect != lastAspect {
            lastAspect = aspect
            DispatchQueue.main.async { self.state.imageAspect = aspect }
        }
        if findPageRequested {
            findPageRequested = false
            let found = pages.detect(frame)
            DispatchQueue.main.async {
                if let found {
                    self.setQuad(found)
                    self.state.status = "Found the page. Drag a corner if it's off, then start."
                } else {
                    self.state.status = "Couldn't find a page; drag the corners onto it."
                }
            }
        }
        let now = ProcessInfo.processInfo.systemUptime
        guard tickCapturing, let store, now >= nextLookAt else {
            return
        }
        nextLookAt = now + Self.lookSeconds
        let capturedAt = Date()
        guard let page = images.flatten(CIImage(cvPixelBuffer: frame), quad: tickQuad) else {
            return publish("The corners don't outline a page; pause and move them.")
        }
        let thumb = images.thumb(page)
        let quad = tickQuad
        let result = gate.look(now: now, current: thumb, handOverPage: { hands.handOverPage(frame, quad: quad) })
        switch result {
        case .handOverPage: publish("Hand over the page.")
        case .pageChanging: publish("Page changing.")
        case .unchanged: publish("No new ink.")
        case .tooSoon: publish("New ink; sending shortly.")
        case .send: save(page, thumb: thumb, now: now, capturedAt: capturedAt, to: store)
        }
    }

    /// Sends the page to the server when connected, and saves it to Files either way, so `inkcast debug` can still
    /// read the session.
    private func save(_ page: CIImage, thumb: Thumb, now: TimeInterval, capturedAt: Date, to store: FrameStore) {
        guard let jpeg = images.jpeg(page) else {
            return publish("Couldn't encode the frame.")
        }
        uploader.send(jpeg, capturedAt: capturedAt)
        do {
            try store.save(jpeg)
        } catch {
            return publish("Couldn't save the frame: \(error.localizedDescription)")
        }
        gate.sent(thumb, now: now)
        let frames = store.frames
        DispatchQueue.main.async {
            self.state.frames = frames
            self.state.status = "Saved frame \(frames.count)."
        }
    }

    private func publish(_ status: String) {
        DispatchQueue.main.async { self.state.status = status }
    }

    private static func sessionName() -> String {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.dateFormat = "yyyyMMdd-HHmmss"
        return formatter.string(from: Date())
    }
}
