import Foundation
import InkcastCore

/// Where the link to the server stands, for the status line. Each case but `off` carries the address as shown.
enum Connection: Equatable {
    case off
    case connecting(String)
    case connected(String)
    case unreachable(String)
}

/// Streams the pages the gate lets through to the server's `/phone` WebSocket: a `hello` when the socket opens, a
/// heartbeat every 5 s, and each page as one binary frame message. While started it reconnects with a backoff. A page
/// that comes while it is disconnected is dropped rather than queued, since the next page supersedes it anyway.
/// Everything runs on its own queue, which the socket's delegate calls back on too; `onChange` runs on the main thread.
final class FrameUploader: NSObject, URLSessionWebSocketDelegate {
    /// Called with the connection and the frames sent since `start`.
    var onChange: ((Connection, Int) -> Void)?
    /// Called on the uploader's queue each time a connection opens. The server may be new or restarted, with an empty
    /// board, or pages may have been dropped while the phone was disconnected: either way the page should go again.
    var onOpen: (() -> Void)?

    private static let connectTimeout = 10.0
    private static let heartbeatInterval = 5

    private let queue = DispatchQueue(label: "tech.akbo.inkcast.uploader")
    private let backoff = Backoff()
    private lazy var session: URLSession = {
        let delegateQueue = OperationQueue()
        delegateQueue.underlyingQueue = queue
        delegateQueue.maxConcurrentOperationCount = 1
        let configuration = URLSessionConfiguration.default
        // The server sends nothing on /phone, so the default 60 s wait for data would close a healthy socket.
        configuration.timeoutIntervalForRequest = 24 * 60 * 60
        return URLSession(configuration: configuration, delegate: self, delegateQueue: delegateQueue)
    }()

    // Only touched on `queue`.
    private var address: ServerAddress?
    private var task: URLSessionWebSocketTask?
    private var open = false
    private var failures = 0
    private var seq = 0
    private var sent = 0
    private var heartbeat: DispatchSourceTimer?

    /// Connects to `address` and keeps reconnecting until `stop`. Sequence numbers start again from 1.
    func start(_ address: ServerAddress) {
        queue.async {
            self.disconnect()
            self.address = address
            self.failures = 0
            self.seq = 0
            self.sent = 0
            self.connect()
        }
    }

    func stop() {
        queue.async {
            self.address = nil
            self.disconnect()
            self.publish(.off)
        }
    }

    /// Sends one page captured at `capturedAt`, or drops it when the socket isn't open.
    func send(_ jpeg: Data, capturedAt: Date) {
        queue.async {
            guard self.open, let task = self.task else {
                return
            }
            let capturedAtMs = Int64((capturedAt.timeIntervalSince1970 * 1000).rounded())
            let message = PhoneMessage.frame(seq: self.seq + 1, capturedAt: capturedAtMs, jpeg: [UInt8](jpeg))
            // The server closes the socket on a bigger message; a 1600 px JPEG is far smaller.
            guard message.count <= PhoneMessage.maxFrameBytes else {
                return
            }
            self.seq += 1
            task.send(.data(Data(message))) { error in
                self.queue.async {
                    if error != nil {
                        return self.dropped(task)
                    }
                    guard task === self.task, let address = self.address else {
                        return
                    }
                    self.sent += 1
                    self.publish(.connected(address.display))
                }
            }
        }
    }

    func urlSession(_ session: URLSession, webSocketTask: URLSessionWebSocketTask, didOpenWithProtocol protocol: String?) {
        guard webSocketTask === task, let address else {
            return
        }
        open = true
        failures = 0
        webSocketTask.send(.string(PhoneMessage.hello(pairingToken: PhoneMessage.lanPairingToken))) { error in
            if error != nil {
                self.queue.async { self.dropped(webSocketTask) }
            }
        }
        startHeartbeat(webSocketTask)
        receive(webSocketTask)
        publish(.connected(address.display))
        onOpen?()
    }

    func urlSession(
        _ session: URLSession,
        webSocketTask: URLSessionWebSocketTask,
        didCloseWith closeCode: URLSessionWebSocketTask.CloseCode,
        reason: Data?
    ) {
        dropped(webSocketTask)
    }

    func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
        dropped(task)
    }

    private func connect() {
        guard let address else {
            return
        }
        guard let url = URL(string: address.url) else {
            return publish(.unreachable(address.display))
        }
        let task = session.webSocketTask(with: url)
        self.task = task
        // After a failure the status stays at "can't reach" until a retry gets through, rather than flickering.
        if failures == 0 {
            publish(.connecting(address.display))
        }
        task.resume()
        queue.asyncAfter(deadline: .now() + Self.connectTimeout) {
            if task === self.task, !self.open {
                self.dropped(task)
            }
        }
    }

    /// Tears down `task` if it is the current one, and tries again after the backoff while still started.
    private func dropped(_ task: URLSessionTask) {
        guard task === self.task else {
            return
        }
        disconnect()
        guard let address else {
            return
        }
        failures += 1
        publish(.unreachable(address.display))
        queue.asyncAfter(deadline: .now() + backoff.delay(afterFailures: failures)) {
            // A stop, or a start somewhere else, since the drop makes this retry stale.
            if self.address == address, self.task == nil {
                self.connect()
            }
        }
    }

    private func disconnect() {
        heartbeat?.cancel()
        heartbeat = nil
        open = false
        task?.cancel(with: .normalClosure, reason: nil)
        task = nil
    }

    private func startHeartbeat(_ task: URLSessionWebSocketTask) {
        let timer = DispatchSource.makeTimerSource(queue: queue)
        timer.schedule(deadline: .now() + .seconds(Self.heartbeatInterval), repeating: .seconds(Self.heartbeatInterval))
        timer.setEventHandler {
            let sentAt = Int64((Date().timeIntervalSince1970 * 1000).rounded())
            task.send(.string(PhoneMessage.heartbeat(sentAt: sentAt))) { error in
                if error != nil {
                    self.queue.async { self.dropped(task) }
                }
            }
        }
        timer.resume()
        heartbeat = timer
    }

    /// The server sends nothing on `/phone`, but a pending receive is what notices the socket closing.
    private func receive(_ task: URLSessionWebSocketTask) {
        task.receive { result in
            self.queue.async {
                switch result {
                case .success where task === self.task: self.receive(task)
                case .success: break
                case .failure: self.dropped(task)
                }
            }
        }
    }

    private func publish(_ connection: Connection) {
        let sent = sent
        DispatchQueue.main.async { self.onChange?(connection, sent) }
    }
}
