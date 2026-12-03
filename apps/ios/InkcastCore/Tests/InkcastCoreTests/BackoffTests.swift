import InkcastCore
import XCTest

final class BackoffTests: XCTestCase {
    func testDoublesFromOneSecond() {
        let backoff = Backoff()
        XCTAssertEqual((1...5).map(backoff.delay(afterFailures:)), [1, 2, 4, 8, 16])
    }

    func testStopsAtThirtySeconds() {
        let backoff = Backoff()
        XCTAssertEqual(backoff.delay(afterFailures: 6), 30)
        XCTAssertEqual(backoff.delay(afterFailures: 1000), 30)
    }
}
