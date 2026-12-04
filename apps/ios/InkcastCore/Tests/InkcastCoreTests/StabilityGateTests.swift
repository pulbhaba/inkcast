import InkcastCore
import XCTest

final class StabilityGateTests: XCTestCase {
    /// A white 20x20 thumb with `inked` pixels drawn black from the top left.
    private func page(inked: Int = 0) -> Thumb {
        Thumb(width: 20, height: 20, pixels: (0..<400).map { $0 < inked ? 0 : 255 })
    }

    private func look(_ gate: inout StabilityGate, at now: Double, _ thumb: Thumb, hand: Bool = false) -> GateResult {
        gate.look(now: now, current: thumb, handOverPage: { hand })
    }

    func testFirstLookWaitsForThePageToSettle() {
        var gate = StabilityGate()
        XCTAssertEqual(look(&gate, at: 0, page()), .pageChanging)
        XCTAssertEqual(look(&gate, at: 0.25, page()), .pageChanging)
        XCTAssertEqual(look(&gate, at: 0.75, page()), .send)
    }

    func testNewInkGoesOnceThePenHasLiftedForTheSettleTime() {
        var gate = StabilityGate()
        gate.sent(page(), now: 0)
        XCTAssertEqual(look(&gate, at: 1.0, page(inked: 10)), .pageChanging)
        XCTAssertEqual(look(&gate, at: 1.25, page(inked: 30)), .pageChanging)
        XCTAssertEqual(look(&gate, at: 1.5, page(inked: 30)), .pageChanging)
        XCTAssertEqual(look(&gate, at: 1.95, page(inked: 30)), .send)
    }

    func testAPauseShorterThanTheSettleTimeDoesNotCutTheDrawing() {
        var gate = StabilityGate()
        gate.sent(page(), now: 0)
        XCTAssertEqual(look(&gate, at: 1.0, page(inked: 10)), .pageChanging)
        XCTAssertEqual(look(&gate, at: 1.5, page(inked: 10)), .pageChanging)
        XCTAssertEqual(look(&gate, at: 1.6, page(inked: 40)), .pageChanging)
        XCTAssertEqual(look(&gate, at: 2.0, page(inked: 40)), .pageChanging)
    }

    func testAPageMatchingTheLastOneSentIsNotSentAgain() {
        var gate = StabilityGate()
        gate.sent(page(inked: 30), now: 0)
        for now in stride(from: 1.0, to: 10.0, by: 0.25) {
            XCTAssertEqual(look(&gate, at: now, page(inked: 30)), .unchanged)
        }
    }

    func testAHandOverThePageHoldsItBackUntilItGoes() {
        var gate = StabilityGate()
        gate.sent(page(), now: 0)
        _ = look(&gate, at: 1.0, page(inked: 30))
        XCTAssertEqual(look(&gate, at: 2.0, page(inked: 30), hand: true), .handOverPage)
        XCTAssertEqual(look(&gate, at: 2.25, page(inked: 30)), .send)
    }

    func testTheHandIsLookedForOnlyWhenThePageWouldGo() {
        var gate = StabilityGate()
        gate.sent(page(), now: 0)
        var asked = 0
        _ = gate.look(now: 1.0, current: page(inked: 30), handOverPage: { asked += 1; return false })
        XCTAssertEqual(asked, 0)
        _ = gate.look(now: 2.0, current: page(inked: 30), handOverPage: { asked += 1; return false })
        XCTAssertEqual(asked, 1)
    }

    func testNewInkOnAPageThatNeverSettlesGoesAfterTheLongestWait() {
        var gate = StabilityGate()
        gate.sent(page(), now: 0)
        var results: [GateResult] = []
        for (step, now) in stride(from: 1.0, through: 5.0, by: 0.25).enumerated() {
            results.append(look(&gate, at: now, page(inked: step.isMultiple(of: 2) ? 30 : 40)))
        }
        XCTAssertEqual(results.dropLast(), Array(repeating: .pageChanging, count: results.count - 1))
        XCTAssertEqual(results.last, .send)
    }

    func testPagesGoNoCloserThanTheShortestGap() {
        var gate = StabilityGate()
        gate.minGapSeconds = 3
        gate.sent(page(), now: 0)
        _ = look(&gate, at: 0.25, page(inked: 30))
        XCTAssertEqual(look(&gate, at: 1.0, page(inked: 30)), .tooSoon)
        XCTAssertEqual(look(&gate, at: 3.0, page(inked: 30)), .send)
    }

    func testForgettingTheLastPageSendsTheSamePageAgain() {
        var gate = StabilityGate()
        gate.sent(page(inked: 30), now: 0)
        XCTAssertEqual(look(&gate, at: 1.0, page(inked: 30)), .unchanged)
        gate.forgetSent()
        XCTAssertEqual(look(&gate, at: 2.0, page(inked: 30)), .send)
    }

    func testNoiseBelowThePixelThresholdIsIgnored() {
        var gate = StabilityGate()
        gate.sent(page(), now: 0)
        let noisy = Thumb(width: 20, height: 20, pixels: Array(repeating: 240, count: 400))
        XCTAssertEqual(look(&gate, at: 1.0, noisy), .unchanged)
    }
}
