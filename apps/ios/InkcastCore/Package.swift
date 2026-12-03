// swift-tools-version: 6.0
// The capture app's pure logic, with no Apple frameworks, so `swift test` runs it on macOS and Linux alike.
import PackageDescription

let package = Package(
    name: "InkcastCore",
    platforms: [.iOS(.v17), .macOS(.v14)],
    products: [
        .library(name: "InkcastCore", targets: ["InkcastCore"]),
    ],
    targets: [
        .target(name: "InkcastCore"),
        .testTarget(name: "InkcastCoreTests", dependencies: ["InkcastCore"]),
    ]
)
