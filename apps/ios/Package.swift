// swift-tools-version: 6.0
// The app as a Swift package, for xtool: `xtool dev` builds it into an app on Linux or macOS and installs it on a
// phone over USB. `project.yml` builds the same sources with Xcode.
import PackageDescription

let package = Package(
    name: "Inkcast",
    platforms: [.iOS(.v17)],
    products: [
        .library(name: "Inkcast", targets: ["Inkcast"]),
    ],
    dependencies: [
        .package(path: "InkcastCore"),
    ],
    targets: [
        .target(
            name: "Inkcast",
            dependencies: ["InkcastCore"],
            path: "Inkcast",
            exclude: ["Info.plist"],
            swiftSettings: [.swiftLanguageMode(.v5)]
        ),
    ]
)
