import Foundation

/// Saves each page the gate sends as <session>/frame-0001.jpg, and so on, in the app's Documents folder, which the
/// Files app shows under On My iPhone › Inkcast. They are kept even when the server gets them, so `inkcast debug` can
/// replay a session offline.
final class FrameStore {
    let session: String
    private let folder: URL
    private(set) var frames: [URL] = []

    init(session: String) throws {
        self.session = session
        folder = URL.documentsDirectory.appending(path: session, directoryHint: .isDirectory)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
    }

    func save(_ jpeg: Data) throws {
        let frame = folder.appending(path: String(format: "frame-%04d.jpg", frames.count + 1))
        try jpeg.write(to: frame, options: .atomic)
        frames.append(frame)
    }
}
