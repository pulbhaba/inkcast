import InkcastCore
import XCTest

final class StabilityGateTests: XCTestCase {
    private let gate = StabilityGate()

    /// A white 20x20 thumb with `inked` pixels drawn black from the top left.
    private func page(inked: Int = 0) -> Thumb {
        Thumb(width: 20, height: 20, pixels: (0..<400).map { $0 < inked ? 0 : 255 })
    }

    func testFirstTickWaitsForASecondLook() {
        XCTAssertEqual(gate.decide(previous: nil, current: page(), lastSent: nil, handOverPage: false), .pageChanging)
    }

    func testFirstStillPageIsSent() {
        XCTAssertEqual(gate.decide(previous: page(), current: page(), lastSent: nil, handOverPage: false), .send)
    }

    func testHandOverThePageHoldsTheTickBack() {
        XCTAssertEqual(gate.decide(previous: page(inked: 10), current: page(inked: 10), lastSent: page(), handOverPage: true), .handOverPage)
    }

    func testPageStillBeingDrawnOnIsNotSent() {
        XCTAssertEqual(gate.decide(previous: page(inked: 10), current: page(inked: 30), lastSent: page(), handOverPage: false), .pageChanging)
    }

    func testStillPageWithNewInkIsSent() {
        XCTAssertEqual(gate.decide(previous: page(inked: 30), current: page(inked: 30), lastSent: page(), handOverPage: false), .send)
    }

    func testStillPageMatchingTheLastOneSentIsNotSentAgain() {
        XCTAssertEqual(gate.decide(previous: page(inked: 30), current: page(inked: 30), lastSent: page(inked: 30), handOverPage: false), .unchanged)
    }

    func testNoiseBelowThePixelThresholdIsIgnored() {
        let noisy = Thumb(width: 20, height: 20, pixels: Array(repeating: 240, count: 400))
        XCTAssertEqual(gate.decide(previous: page(), current: noisy, lastSent: page(), handOverPage: false), .unchanged)
    }
}
