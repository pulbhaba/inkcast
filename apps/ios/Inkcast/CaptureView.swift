import AVFoundation
import SwiftUI

/// The preview with the page outline, the session's progress, and the controls.
struct CaptureView: View {
    @ObservedObject var controller: CaptureController

    var body: some View {
        let state = controller.state
        VStack(spacing: 0) {
            ZStack {
                Color.black
                CameraPreview(session: controller.camera.session)
                CornerOverlay(quad: state.quad, imageAspect: state.imageAspect, enabled: !state.capturing, onMove: controller.moveCorner)
            }
            VStack(alignment: .leading, spacing: 8) {
                Text(state.status).font(.headline)
                Text("Session \(state.session ?? "not started") · \(state.frames.count) frame(s) in Files › Inkcast")
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
                Text(Self.describe(state.connection, sent: state.framesSent, hasServer: !state.server.allSatisfy(\.isWhitespace)))
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
                // A sample address as the placeholder read as one already typed in, so the placeholder only names the field.
                TextField("Server address (empty: only save frames)", text: Binding(get: { state.server }, set: controller.setServer))
                    .textFieldStyle(.roundedBorder)
                    .keyboardType(.URL)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
                    .disabled(state.capturing)
                Picker("Send at most every", selection: Binding(get: { state.intervalSeconds }, set: controller.setInterval)) {
                    ForEach(1...3, id: \.self) { seconds in
                        Text("\(seconds) s").tag(seconds)
                    }
                }
                .pickerStyle(.segmented)
                HStack {
                    if state.capturing {
                        Button("Pause", action: controller.pause).buttonStyle(.borderedProminent)
                    } else {
                        Button("Start", action: controller.start).buttonStyle(.borderedProminent)
                        Button("Find page", action: controller.findPage).buttonStyle(.bordered)
                    }
                    ShareLink(items: state.frames) { Text("Share") }
                        .buttonStyle(.bordered)
                        .disabled(state.frames.isEmpty)
                    Button("New session", action: controller.newSession)
                        .buttonStyle(.bordered)
                        .disabled(state.capturing || state.session == nil)
                }
            }
            .padding()
        }
        .onAppear(perform: controller.startCamera)
    }

    private static func describe(_ connection: Connection, sent: Int, hasServer: Bool) -> String {
        let link = switch connection {
        case .off: hasServer ? "Not connected" : "No server address, so frames are only saved"
        case let .connecting(server): "Connecting to \(server)…"
        case let .connected(server): "Connected to \(server)"
        case let .unreachable(server): "Can't reach the server at \(server)"
        }
        return "\(link) · \(sent) frame(s) sent"
    }
}

/// Shows `content` once the camera may be used, and asks for it until then.
struct CameraPermission<Content: View>: View {
    @ViewBuilder let content: () -> Content
    @State private var status = AVCaptureDevice.authorizationStatus(for: .video)

    var body: some View {
        switch status {
        case .authorized:
            content()
        case .notDetermined:
            ProgressView().task {
                _ = await AVCaptureDevice.requestAccess(for: .video)
                status = AVCaptureDevice.authorizationStatus(for: .video)
            }
        default:
            VStack(spacing: 16) {
                Text("Inkcast needs the camera to watch the page.").font(.headline)
                Button("Open Settings") {
                    if let settings = URL(string: UIApplication.openSettingsURLString) {
                        UIApplication.shared.open(settings)
                    }
                }
            }
            .padding()
        }
    }
}
