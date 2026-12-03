import SwiftUI

@main
struct InkcastApp: App {
    @StateObject private var controller = CaptureController()

    var body: some Scene {
        WindowGroup {
            CameraPermission {
                CaptureView(controller: controller)
            }
            // The phone sits on a mount over the desk for the whole session.
            .onAppear { UIApplication.shared.isIdleTimerDisabled = true }
        }
    }
}
