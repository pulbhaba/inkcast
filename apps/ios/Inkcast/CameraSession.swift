import AVFoundation

enum CameraError: LocalizedError {
    case noCamera
    case unsupported

    var errorDescription: String? {
        switch self {
        case .noCamera: "This device has no back camera."
        case .unsupported: "The camera can't stream video to the app."
        }
    }
}

/// The back camera: a 4:3 stream, turned upright for a portrait phone, handed frame by frame to `onFrame` on
/// `queue`. The preview layer shows the same stream.
final class CameraSession: NSObject, AVCaptureVideoDataOutputSampleBufferDelegate {
    let session = AVCaptureSession()
    /// Frames arrive on this queue, and every tick runs on it.
    let queue = DispatchQueue(label: "app.inkcast.capture.camera")
    /// Set before `start()`.
    var onFrame: ((CVPixelBuffer) -> Void)?
    private var device: AVCaptureDevice?

    func start() throws {
        guard device == nil else {
            return
        }
        guard let camera = AVCaptureDevice.default(.builtInWideAngleCamera, for: .video, position: .back) else {
            throw CameraError.noCamera
        }
        try connect(camera)
        device = camera
        queue.async { self.session.startRunning() }
    }

    private func connect(_ camera: AVCaptureDevice) throws {
        let input = try AVCaptureDeviceInput(device: camera)
        let output = AVCaptureVideoDataOutput()
        output.alwaysDiscardsLateVideoFrames = true
        output.videoSettings = [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA]
        output.setSampleBufferDelegate(self, queue: queue)

        session.beginConfiguration()
        defer { session.commitConfiguration() }
        session.sessionPreset = .inputPriority
        guard session.canAddInput(input), session.canAddOutput(output) else {
            throw CameraError.unsupported
        }
        session.addInput(input)
        session.addOutput(output)
        if let format = Self.fourByThree(camera.formats) {
            try camera.lockForConfiguration()
            camera.activeFormat = format
            camera.unlockForConfiguration()
        }
        if let connection = output.connection(with: .video), connection.isVideoRotationAngleSupported(90) {
            connection.videoRotationAngle = 90
        }
    }

    /// Focuses once on the middle of the frame and holds it there, and locks exposure and white balance.
    func lock() {
        configure { device in
            if device.isFocusPointOfInterestSupported {
                device.focusPointOfInterest = CGPoint(x: 0.5, y: 0.5)
            }
            // Focuses once, then stays locked.
            if device.isFocusModeSupported(.autoFocus) {
                device.focusMode = .autoFocus
            }
            if device.isExposureModeSupported(.locked) {
                device.exposureMode = .locked
            }
            if device.isWhiteBalanceModeSupported(.locked) {
                device.whiteBalanceMode = .locked
            }
        }
    }

    func unlock() {
        configure { device in
            if device.isFocusModeSupported(.continuousAutoFocus) {
                device.focusMode = .continuousAutoFocus
            }
            if device.isExposureModeSupported(.continuousAutoExposure) {
                device.exposureMode = .continuousAutoExposure
            }
            if device.isWhiteBalanceModeSupported(.continuousAutoWhiteBalance) {
                device.whiteBalanceMode = .continuousAutoWhiteBalance
            }
        }
    }

    func captureOutput(_ output: AVCaptureOutput, didOutput sampleBuffer: CMSampleBuffer, from connection: AVCaptureConnection) {
        if let buffer = CMSampleBufferGetImageBuffer(sampleBuffer) {
            onFrame?(buffer)
        }
    }

    private func configure(_ change: @escaping (AVCaptureDevice) -> Void) {
        queue.async {
            guard let device = self.device, (try? device.lockForConfiguration()) != nil else {
                return
            }
            change(device)
            device.unlockForConfiguration()
        }
    }

    /// The largest 4:3 format up to 3264 px wide: big enough that a page filling most of the frame flattens to about
    /// 1600 px, small enough to turn into an image every tick.
    private static func fourByThree(_ formats: [AVCaptureDevice.Format]) -> AVCaptureDevice.Format? {
        var best: AVCaptureDevice.Format?
        var bestWidth: Int32 = 0
        for format in formats {
            let size = CMVideoFormatDescriptionGetDimensions(format.formatDescription)
            let fourByThree = size.width * 3 == size.height * 4
            if fourByThree, size.width <= 3264, size.width > bestWidth {
                best = format
                bestWidth = size.width
            }
        }
        return best
    }
}
