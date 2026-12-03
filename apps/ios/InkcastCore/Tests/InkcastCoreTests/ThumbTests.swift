import InkcastCore
import XCTest

final class ThumbTests: XCTestCase {
    func testGreysRGBAWithRec601Weights() {
        let thumb = Thumb(width: 3, height: 1, rgba: [255, 0, 0, 255, 0, 255, 0, 255, 255, 255, 255, 255])
        XCTAssertEqual(thumb.pixels, [76, 149, 255])
    }

    func testCountsPixelsThatMovedPastTheThreshold() {
        let before = Thumb(width: 2, height: 2, pixels: [10, 10, 10, 10])
        let after = Thumb(width: 2, height: 2, pixels: [10, 30, 60, 10])
        XCTAssertEqual(before.changedPixels(from: after, threshold: 24), 1)
    }

    func testThumbsOfDifferentSizesDifferEverywhere() {
        let square = Thumb(width: 2, height: 2, pixels: [0, 0, 0, 0])
        let row = Thumb(width: 4, height: 1, pixels: [0, 0, 0, 0])
        XCTAssertEqual(square.changedPixels(from: row, threshold: 24), 4)
    }
}
