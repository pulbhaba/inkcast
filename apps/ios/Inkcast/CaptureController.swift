import CoreImage
import Foundation
import InkcastCore

struct CaptureState {
    var capturing = false
    var intervalSeconds = 2
    var quad = PageQuad.standard
    /// Width over height of the upright camera image; 3:4 until the first frame says otherwise.
    var imageAspect = 3.0 / 4.0
    var session: String?
    var frames: [URL] = []
    var status = "Drag the corners onto the page, or find it, then start."
}

/// Runs one tick every `intervalSeconds` while capturing: flattens the page, checks it with the `StabilityGate` and
/// saves the pages it lets through. `state` lives on the main thread; ticks run on the camera's queue and keep their
/// own copy of the settings, so the two threads share nothing but the messages between them.
final class CaptureController: ObservableObject {
    @Published private(set) var state = CaptureState()
    let camera = CameraSession()

    private let images = PageImages()
    private let hands = HandDetector()
    private let pages = PageDetector()
    private let gate = StabilityGate()

    // Only touched on the camera's queue.
    private var tickQuad = PageQuad.standard
    private var tickInterval = 2
    private var tickCapturing = false
    private var findPageRequested = false
    private var store: FrameStore?
    private var previous: Thumb?
    private var lastSaved: Thumb?
    private var nextTickAt: TimeInterval = 0
    private var lastAspect = 0.0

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
        camera.queue.async { self.tickInterval = seconds }
    }

    /// Puts the corners on the page Vision finds in the next frame.
    func findPage() {
        state.status = "Looking for the page."
        camera.queue.async { self.findPageRequested = true }
    }

    func start() {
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
            self.previous = nil
            self.nextTickAt = 0
            self.tickCapturing = true
        }
    }

    func pause() {
        state.capturing = false
        state.status = "Paused."
        camera.unlock()
        camera.queue.async { self.tickCapturing = false }
    }

    /// Ends the session; the next start begins a new folder of frames. Only while paused.
    func newSession() {
        state.session = nil
        state.frames = []
        state.status = "Drag the corners onto the page, or find it, then start."
        camera.queue.async {
            self.store = nil
            self.previous = nil
            self.lastSaved = nil
        }
    }

    private func setQuad(_ quad: PageQuad) {
        state.quad = quad
        camera.queue.async { self.tickQuad = quad }
    }

    /// Called on the camera's queue for every frame; does nothing more unless a tick is due.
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
        guard tickCapturing, let store, now >= nextTickAt else {
            return
        }
        nextTickAt = now + Double(tickInterval)
        guard let page = images.flatten(CIImage(cvPixelBuffer: frame), quad: tickQuad) else {
            return publish("The corners don't outline a page; pause and move them.")
        }
        let thumb = images.thumb(page)
        let handOverPage = hands.handOverPage(frame, quad: tickQuad)
        let result = gate.decide(previous: previous, current: thumb, lastSent: lastSaved, handOverPage: handOverPage)
        previous = thumb
        switch result {
        case .handOverPage: publish("Hand over the page.")
        case .pageChanging: publish("Page changing.")
        case .unchanged: publish("No new ink.")
        case .send: save(page, thumb: thumb, to: store)
        }
    }

    private func save(_ page: CIImage, thumb: Thumb, to store: FrameStore) {
        guard let jpeg = images.jpeg(page) else {
            return publish("Couldn't encode the frame.")
        }
        do {
            try store.save(jpeg)
        } catch {
            return publish("Couldn't save the frame: \(error.localizedDescription)")
        }
        lastSaved = thumb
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
